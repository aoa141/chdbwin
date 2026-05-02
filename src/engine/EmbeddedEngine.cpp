#include "EmbeddedEngine.h"

#include <chrono>
#include <cctype>
#include <iostream>
#include <numeric>
#include <stdexcept>

namespace ChDB
{

std::unique_ptr<EmbeddedEngine, EmbeddedEngine::Deleter> EmbeddedEngine::instance;
std::mutex EmbeddedEngine::instance_mutex;

EmbeddedEngine & EmbeddedEngine::getInstance()
{
    std::lock_guard<std::mutex> lock(instance_mutex);
    if (!instance)
        instance = std::unique_ptr<EmbeddedEngine, Deleter>(new EmbeddedEngine());
    return *instance;
}

void EmbeddedEngine::releaseInstance()
{
    std::lock_guard<std::mutex> lock(instance_mutex);
    instance.reset();
}

void EmbeddedEngine::initialize(const std::string & path)
{
    std::lock_guard<std::mutex> lock(engine_mutex);
    db_path = path;
    initialized = true;
}

std::string EmbeddedEngine::trim(const std::string & s)
{
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string EmbeddedEngine::toUpper(const std::string & s)
{
    std::string result = s;
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return result;
}

std::vector<std::string> EmbeddedEngine::splitComma(const std::string & s)
{
    std::vector<std::string> parts;
    int paren_depth = 0;
    std::string current;
    for (char c : s)
    {
        if (c == '(') paren_depth++;
        else if (c == ')') paren_depth--;
        else if (c == ',' && paren_depth == 0)
        {
            parts.push_back(trim(current));
            current.clear();
            continue;
        }
        current += c;
    }
    if (!current.empty())
        parts.push_back(trim(current));
    return parts;
}

ColumnValue EmbeddedEngine::evaluateExpression(const std::string & expr, const ResultSet * context, size_t row_idx)
{
    std::string trimmed = trim(expr);

    // Check for string literal
    if (trimmed.size() >= 2 && trimmed.front() == '\'' && trimmed.back() == '\'')
        return ColumnValue(trimmed.substr(1, trimmed.size() - 2));

    // Arithmetic: check for + - * / operators BEFORE numeric literals
    // so that "10 + 20" is handled as arithmetic, not as numeric "10"
    for (const char * op : {" + ", " - ", " * ", " / "})
    {
        size_t pos = trimmed.find(op);
        if (pos != std::string::npos)
        {
            auto left = evaluateExpression(trimmed.substr(0, pos), context, row_idx);
            auto right = evaluateExpression(trimmed.substr(pos + 3), context, row_idx);
            if (left.type == ColumnValue::INT64 && right.type == ColumnValue::INT64)
            {
                switch (op[1])
                {
                    case '+': return ColumnValue(left.i64 + right.i64);
                    case '-': return ColumnValue(left.i64 - right.i64);
                    case '*': return ColumnValue(left.i64 * right.i64);
                    case '/': return right.i64 != 0 ? ColumnValue(left.i64 / right.i64) : ColumnValue();
                }
            }
            else
            {
                double l = left.type == ColumnValue::FLOAT64 ? left.f64 : static_cast<double>(left.i64);
                double r = right.type == ColumnValue::FLOAT64 ? right.f64 : static_cast<double>(right.i64);
                switch (op[1])
                {
                    case '+': return ColumnValue(l + r);
                    case '-': return ColumnValue(l - r);
                    case '*': return ColumnValue(l * r);
                    case '/': return r != 0.0 ? ColumnValue(l / r) : ColumnValue();
                }
            }
        }
    }

    // Check for numeric literal
    if (!trimmed.empty() && (std::isdigit(static_cast<unsigned char>(trimmed[0])) || trimmed[0] == '-'))
    {
        bool has_dot = trimmed.find('.') != std::string::npos;
        try
        {
            if (has_dot)
                return ColumnValue(std::stod(trimmed));
            else
                return ColumnValue(static_cast<int64_t>(std::stoll(trimmed)));
        }
        catch (...) {}
    }

    // Check for NULL
    if (toUpper(trimmed) == "NULL")
        return ColumnValue();

    // Check for simple functions
    std::string upper = toUpper(trimmed);

    if (upper == "NOW()" || upper == "CURRENT_TIMESTAMP()")
        return ColumnValue(std::string("2026-05-01 00:00:00"));

    if (upper.substr(0, 8) == "VERSION(" || upper == "VERSION()")
        return ColumnValue(std::string("chDB Windows 1.0.0"));

    if (upper == "DATABASE()" || upper == "CURRENTDATABASE()")
        return ColumnValue(db_path.empty() ? std::string(":memory:") : db_path);

    // Column reference in context
    if (context && !context->column_names.empty())
    {
        for (size_t i = 0; i < context->column_names.size(); i++)
        {
            if (context->column_names[i] == trimmed && row_idx < context->rows.size())
                return context->rows[row_idx][i];
        }
    }

    // Alias handling: "expr AS name" - return the expression part
    {
        std::regex alias_re(R"(^(.+?)\s+[Aa][Ss]\s+(\w+)$)");
        std::smatch match;
        if (std::regex_match(trimmed, match, alias_re))
            return evaluateExpression(match[1].str(), context, row_idx);
    }

    // Unknown - return as string
    return ColumnValue(trimmed);
}

CHDB::MaterializedQueryResultPtr EmbeddedEngine::executeQuery(
    const std::string & query,
    const std::string & format)
{
    std::lock_guard<std::mutex> lock(engine_mutex);

    auto start = std::chrono::steady_clock::now();

    try
    {
        std::string trimmed = trim(query);
        // Remove trailing semicolon
        if (!trimmed.empty() && trimmed.back() == ';')
            trimmed.pop_back();
        trimmed = trim(trimmed);

        std::string upper = toUpper(trimmed);

        ResultSet rs;

        if (upper.substr(0, 6) == "SELECT")
        {
            rs = executeSelect(trimmed);
        }
        else if (upper.substr(0, 12) == "CREATE TABLE")
        {
            if (executeCreateTable(trimmed))
            {
                auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                auto buf = std::make_unique<std::vector<char>>();
                return std::make_unique<CHDB::MaterializedQueryResult>(
                    std::move(buf), elapsed, 0, 0, 0, 0);
            }
            else
            {
                return std::make_unique<CHDB::MaterializedQueryResult>("Failed to create table");
            }
        }
        else if (upper.substr(0, 11) == "INSERT INTO")
        {
            if (executeInsert(trimmed))
            {
                auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                auto buf = std::make_unique<std::vector<char>>();
                return std::make_unique<CHDB::MaterializedQueryResult>(
                    std::move(buf), elapsed, 0, 0, 0, 0);
            }
            else
            {
                return std::make_unique<CHDB::MaterializedQueryResult>("Failed to insert data");
            }
        }
        else if (upper.substr(0, 10) == "DROP TABLE")
        {
            if (executeDropTable(trimmed))
            {
                auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                auto buf = std::make_unique<std::vector<char>>();
                return std::make_unique<CHDB::MaterializedQueryResult>(
                    std::move(buf), elapsed, 0, 0, 0, 0);
            }
            else
            {
                return std::make_unique<CHDB::MaterializedQueryResult>("Failed to drop table");
            }
        }
        else if (upper == "SHOW TABLES" || upper == "SHOW TABLES;")
        {
            rs = executeShowTables();
        }
        else if (upper.substr(0, 8) == "DESCRIBE" || upper.substr(0, 4) == "DESC")
        {
            std::string table_name;
            if (upper.substr(0, 8) == "DESCRIBE")
                table_name = trim(trimmed.substr(8));
            else
                table_name = trim(trimmed.substr(4));
            rs = executeDescribe(table_name);
        }
        else
        {
            return std::make_unique<CHDB::MaterializedQueryResult>(
                "Unsupported query: " + trimmed);
        }

        auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::string output = formatResult(rs, format);

        auto buf = std::make_unique<std::vector<char>>(output.begin(), output.end());
        uint64_t rows = static_cast<uint64_t>(rs.rows.size());
        uint64_t bytes = static_cast<uint64_t>(output.size());

        return std::make_unique<CHDB::MaterializedQueryResult>(
            std::move(buf), elapsed, rows, bytes, rows, bytes);
    }
    catch (const std::exception & e)
    {
        return std::make_unique<CHDB::MaterializedQueryResult>(
            std::string("Error: ") + e.what());
    }
}

ResultSet EmbeddedEngine::executeSelect(const std::string & query)
{
    ResultSet rs;
    std::string upper = toUpper(query);

    // Find FROM clause position (if any)
    size_t from_pos = std::string::npos;
    {
        // Simple search for " FROM " - not inside quotes
        std::string upper_q = toUpper(query);
        size_t pos = upper_q.find(" FROM ");
        if (pos != std::string::npos)
            from_pos = pos;
    }

    // Extract the select expression list
    std::string select_expr_str;
    if (from_pos != std::string::npos)
        select_expr_str = query.substr(6, from_pos - 6); // skip "SELECT"
    else
        select_expr_str = query.substr(6);

    select_expr_str = trim(select_expr_str);

    // If there's a FROM clause, get the table
    ResultSet * table_context = nullptr;
    ResultSet table_data;
    std::string where_clause;

    if (from_pos != std::string::npos)
    {
        std::string rest = trim(query.substr(from_pos + 6));
        // Extract table name (stop at WHERE, ORDER, LIMIT, GROUP, etc.)
        std::string table_name;
        std::string upper_rest = toUpper(rest);
        size_t end_pos = rest.size();
        for (const char * kw : {"WHERE ", "ORDER ", "LIMIT ", "GROUP ", "HAVING "})
        {
            size_t p = upper_rest.find(kw);
            if (p != std::string::npos && p < end_pos)
                end_pos = p;
        }
        table_name = trim(rest.substr(0, end_pos));

        // Extract WHERE clause if present
        size_t where_pos = upper_rest.find("WHERE ");
        if (where_pos != std::string::npos)
        {
            std::string after_where = rest.substr(where_pos + 6);
            // Stop at ORDER/LIMIT/GROUP
            std::string upper_aw = toUpper(after_where);
            size_t wend = after_where.size();
            for (const char * kw : {"ORDER ", "LIMIT ", "GROUP "})
            {
                size_t p = upper_aw.find(kw);
                if (p != std::string::npos && p < wend)
                    wend = p;
            }
            where_clause = trim(after_where.substr(0, wend));
        }

        auto it = tables.find(table_name);
        if (it == tables.end())
            throw std::runtime_error("Table not found: " + table_name);

        auto & tbl = it->second;
        table_data.column_names.reserve(tbl.columns.size());
        for (auto & col : tbl.columns)
            table_data.column_names.push_back(col.name);
        table_data.rows = tbl.rows;
        table_context = &table_data;
    }

    // Parse select expressions
    auto expressions = splitComma(select_expr_str);

    // Handle SELECT *
    if (expressions.size() == 1 && trim(expressions[0]) == "*" && table_context)
    {
        rs.column_names = table_context->column_names;
        if (where_clause.empty())
        {
            rs.rows = table_context->rows;
        }
        else
        {
            // Apply WHERE filter
            for (size_t row_idx = 0; row_idx < table_context->rows.size(); row_idx++)
            {
                bool passes = true;
                for (const char * op : {" != ", " = ", " >= ", " <= ", " > ", " < "})
                {
                    size_t op_pos = where_clause.find(op);
                    if (op_pos != std::string::npos)
                    {
                        auto left_val = evaluateExpression(trim(where_clause.substr(0, op_pos)), table_context, row_idx);
                        auto right_val = evaluateExpression(trim(where_clause.substr(op_pos + strlen(op))), table_context, row_idx);
                        std::string op_str = trim(std::string(op));
                        if (op_str == "=") passes = (left_val.toString() == right_val.toString());
                        else if (op_str == "!=") passes = (left_val.toString() != right_val.toString());
                        else if (op_str == ">")
                        {
                            if (left_val.type == ColumnValue::INT64 && right_val.type == ColumnValue::INT64)
                                passes = left_val.i64 > right_val.i64;
                            else passes = left_val.toString() > right_val.toString();
                        }
                        else if (op_str == "<")
                        {
                            if (left_val.type == ColumnValue::INT64 && right_val.type == ColumnValue::INT64)
                                passes = left_val.i64 < right_val.i64;
                            else passes = left_val.toString() < right_val.toString();
                        }
                        else if (op_str == ">=")
                        {
                            if (left_val.type == ColumnValue::INT64 && right_val.type == ColumnValue::INT64)
                                passes = left_val.i64 >= right_val.i64;
                            else passes = left_val.toString() >= right_val.toString();
                        }
                        else if (op_str == "<=")
                        {
                            if (left_val.type == ColumnValue::INT64 && right_val.type == ColumnValue::INT64)
                                passes = left_val.i64 <= right_val.i64;
                            else passes = left_val.toString() <= right_val.toString();
                        }
                        break;
                    }
                }
                if (passes)
                    rs.rows.push_back(table_context->rows[row_idx]);
            }
        }
        return rs;
    }

    // Build column names from expressions
    for (auto & expr : expressions)
    {
        std::string trimmed_expr = trim(expr);
        // Check for AS alias
        std::regex alias_re(R"(^(.+?)\s+[Aa][Ss]\s+(\w+)$)");
        std::smatch match;
        if (std::regex_match(trimmed_expr, match, alias_re))
            rs.column_names.push_back(match[2].str());
        else
            rs.column_names.push_back(trimmed_expr);
    }

    if (table_context && !table_context->rows.empty())
    {
        // Evaluate for each row in the table
        for (size_t row_idx = 0; row_idx < table_context->rows.size(); row_idx++)
        {
            // Simple WHERE filtering
            if (!where_clause.empty())
            {
                // Very basic: "column = value" or "column > value" etc.
                // For now, skip WHERE filtering for complex cases
                // Support: col = val, col > val, col < val, col != val
                bool passes = true;
                std::string wupper = toUpper(where_clause);

                // Try different operators
                for (const char * op : {" != ", " = ", " >= ", " <= ", " > ", " < "})
                {
                    size_t op_pos = where_clause.find(op);
                    if (op_pos != std::string::npos)
                    {
                        auto left_val = evaluateExpression(trim(where_clause.substr(0, op_pos)), table_context, row_idx);
                        auto right_val = evaluateExpression(trim(where_clause.substr(op_pos + strlen(op))), table_context, row_idx);

                        std::string op_str(op);
                        op_str = trim(op_str);

                        if (op_str == "=")
                            passes = (left_val.toString() == right_val.toString());
                        else if (op_str == "!=")
                            passes = (left_val.toString() != right_val.toString());
                        else if (op_str == ">")
                        {
                            if (left_val.type == ColumnValue::INT64 && right_val.type == ColumnValue::INT64)
                                passes = left_val.i64 > right_val.i64;
                            else
                                passes = left_val.toString() > right_val.toString();
                        }
                        else if (op_str == "<")
                        {
                            if (left_val.type == ColumnValue::INT64 && right_val.type == ColumnValue::INT64)
                                passes = left_val.i64 < right_val.i64;
                            else
                                passes = left_val.toString() < right_val.toString();
                        }
                        else if (op_str == ">=")
                        {
                            if (left_val.type == ColumnValue::INT64 && right_val.type == ColumnValue::INT64)
                                passes = left_val.i64 >= right_val.i64;
                            else
                                passes = left_val.toString() >= right_val.toString();
                        }
                        else if (op_str == "<=")
                        {
                            if (left_val.type == ColumnValue::INT64 && right_val.type == ColumnValue::INT64)
                                passes = left_val.i64 <= right_val.i64;
                            else
                                passes = left_val.toString() <= right_val.toString();
                        }
                        break;
                    }
                }

                if (!passes)
                    continue;
            }

            std::vector<ColumnValue> row;
            for (auto & expr : expressions)
                row.push_back(evaluateExpression(expr, table_context, row_idx));
            rs.rows.push_back(std::move(row));
        }
    }
    else if (!table_context)
    {
        // No FROM clause - evaluate expressions once (e.g., SELECT 1, SELECT 'hello')
        std::vector<ColumnValue> row;
        for (auto & expr : expressions)
            row.push_back(evaluateExpression(expr));
        rs.rows.push_back(std::move(row));
    }

    return rs;
}

bool EmbeddedEngine::executeCreateTable(const std::string & query)
{
    // CREATE TABLE [IF NOT EXISTS] name (col1 Type1, col2 Type2, ...)
    std::string upper = toUpper(query);
    std::string rest = query;

    // Skip "CREATE TABLE"
    rest = trim(rest.substr(12));
    upper = toUpper(rest);

    // Skip "IF NOT EXISTS"
    if (upper.substr(0, 13) == "IF NOT EXISTS")
    {
        rest = trim(rest.substr(13));
        upper = toUpper(rest);
    }

    // Get table name
    size_t paren_pos = rest.find('(');
    if (paren_pos == std::string::npos)
        return false;

    std::string table_name = trim(rest.substr(0, paren_pos));

    // Get column definitions
    size_t close_paren = rest.rfind(')');
    if (close_paren == std::string::npos || close_paren <= paren_pos)
        return false;

    std::string cols_str = rest.substr(paren_pos + 1, close_paren - paren_pos - 1);
    auto col_defs = splitComma(cols_str);

    TableDef table;
    table.name = table_name;

    for (auto & col_def : col_defs)
    {
        std::string trimmed = trim(col_def);
        // Split into name and type
        size_t space_pos = trimmed.find(' ');
        if (space_pos == std::string::npos)
            continue;

        ColumnDef col;
        col.name = trim(trimmed.substr(0, space_pos));
        col.type = trim(trimmed.substr(space_pos + 1));
        table.columns.push_back(std::move(col));
    }

    tables[table_name] = std::move(table);
    return true;
}

bool EmbeddedEngine::executeInsert(const std::string & query)
{
    // INSERT INTO table_name VALUES (v1, v2, ...), (v1, v2, ...)
    // INSERT INTO table_name (col1, col2) VALUES (v1, v2), ...
    std::string upper = toUpper(query);
    std::string rest = trim(query.substr(11)); // skip "INSERT INTO"

    // Get table name
    size_t space_or_paren = rest.find_first_of(" (");
    if (space_or_paren == std::string::npos)
        return false;

    std::string table_name = trim(rest.substr(0, space_or_paren));
    auto it = tables.find(table_name);
    if (it == tables.end())
        return false;

    // Find VALUES keyword
    std::string upper_rest = toUpper(rest);
    size_t values_pos = upper_rest.find("VALUES");
    if (values_pos == std::string::npos)
        return false;

    std::string values_str = rest.substr(values_pos + 6);

    // Parse value tuples: (v1, v2), (v3, v4)
    size_t pos = 0;
    while (pos < values_str.size())
    {
        size_t open = values_str.find('(', pos);
        if (open == std::string::npos) break;

        size_t close = values_str.find(')', open);
        if (close == std::string::npos) break;

        std::string tuple = values_str.substr(open + 1, close - open - 1);
        auto vals = splitComma(tuple);

        std::vector<ColumnValue> row;
        for (auto & v : vals)
            row.push_back(evaluateExpression(v));

        // Pad with NULLs if needed
        while (row.size() < it->second.columns.size())
            row.emplace_back();

        it->second.rows.push_back(std::move(row));
        pos = close + 1;
    }

    return true;
}

bool EmbeddedEngine::executeDropTable(const std::string & query)
{
    std::string upper = toUpper(query);
    std::string rest = trim(query.substr(10)); // skip "DROP TABLE"
    upper = toUpper(rest);

    bool if_exists = false;
    if (upper.substr(0, 9) == "IF EXISTS")
    {
        if_exists = true;
        rest = trim(rest.substr(9));
    }

    std::string table_name = trim(rest);
    auto it = tables.find(table_name);
    if (it == tables.end())
        return if_exists; // not found

    tables.erase(it);
    return true;
}

ResultSet EmbeddedEngine::executeShowTables()
{
    ResultSet rs;
    rs.column_names.push_back("name");
    for (auto & pair : tables)
    {
        std::vector<ColumnValue> row;
        row.push_back(ColumnValue(pair.first));
        rs.rows.push_back(std::move(row));
    }
    return rs;
}

ResultSet EmbeddedEngine::executeDescribe(const std::string & table_name)
{
    std::string name = trim(table_name);
    auto it = tables.find(name);
    if (it == tables.end())
        throw std::runtime_error("Table not found: " + name);

    ResultSet rs;
    rs.column_names = {"name", "type"};
    for (auto & col : it->second.columns)
    {
        std::vector<ColumnValue> row;
        row.push_back(ColumnValue(col.name));
        row.push_back(ColumnValue(col.type));
        rs.rows.push_back(std::move(row));
    }
    return rs;
}

std::string EmbeddedEngine::formatResult(const ResultSet & rs, const std::string & format)
{
    std::string fmt = toUpper(trim(format));

    if (fmt.empty() || fmt == "CSV")
        return formatCSV(rs);
    if (fmt == "TSV" || fmt == "TABSEPARATED")
        return formatTSV(rs);
    if (fmt == "JSON" || fmt == "JSONEACHROW")
        return formatJSON(rs);
    if (fmt == "PRETTY")
        return formatPretty(rs);

    // Default to CSV
    return formatCSV(rs);
}

std::string EmbeddedEngine::formatCSV(const ResultSet & rs)
{
    std::ostringstream oss;

    for (auto & row : rs.rows)
    {
        for (size_t i = 0; i < row.size(); i++)
        {
            if (i > 0) oss << ",";
            if (row[i].type == ColumnValue::STRING)
                oss << "\"" << row[i].str << "\"";
            else
                oss << row[i].toString();
        }
        oss << "\n";
    }

    return oss.str();
}

std::string EmbeddedEngine::formatTSV(const ResultSet & rs)
{
    std::ostringstream oss;

    for (auto & row : rs.rows)
    {
        for (size_t i = 0; i < row.size(); i++)
        {
            if (i > 0) oss << "\t";
            oss << row[i].toString();
        }
        oss << "\n";
    }

    return oss.str();
}

std::string EmbeddedEngine::formatJSON(const ResultSet & rs)
{
    std::ostringstream oss;

    for (size_t r = 0; r < rs.rows.size(); r++)
    {
        oss << "{";
        for (size_t c = 0; c < rs.column_names.size() && c < rs.rows[r].size(); c++)
        {
            if (c > 0) oss << ",";
            oss << "\"" << rs.column_names[c] << "\":";

            auto & val = rs.rows[r][c];
            if (val.type == ColumnValue::STRING)
                oss << "\"" << val.str << "\"";
            else if (val.type == ColumnValue::NULL_VAL)
                oss << "null";
            else
                oss << val.toString();
        }
        oss << "}\n";
    }

    return oss.str();
}

std::string EmbeddedEngine::formatPretty(const ResultSet & rs)
{
    if (rs.column_names.empty())
        return "";

    // Calculate column widths
    std::vector<size_t> widths(rs.column_names.size());
    for (size_t i = 0; i < rs.column_names.size(); i++)
        widths[i] = rs.column_names[i].size();

    for (auto & row : rs.rows)
    {
        for (size_t i = 0; i < row.size() && i < widths.size(); i++)
        {
            size_t len = row[i].toString().size();
            if (len > widths[i])
                widths[i] = len;
        }
    }

    std::ostringstream oss;

    // Header separator
    auto separator = [&]() {
        oss << "+";
        for (size_t w : widths)
            oss << std::string(w + 2, '-') << "+";
        oss << "\n";
    };

    separator();

    // Header
    oss << "|";
    for (size_t i = 0; i < rs.column_names.size(); i++)
    {
        oss << " ";
        oss << rs.column_names[i];
        oss << std::string(widths[i] - rs.column_names[i].size() + 1, ' ') << "|";
    }
    oss << "\n";

    separator();

    // Rows
    for (auto & row : rs.rows)
    {
        oss << "|";
        for (size_t i = 0; i < row.size() && i < widths.size(); i++)
        {
            std::string val = row[i].toString();
            oss << " " << val << std::string(widths[i] - val.size() + 1, ' ') << "|";
        }
        oss << "\n";
    }

    separator();

    return oss.str();
}

} // namespace ChDB
