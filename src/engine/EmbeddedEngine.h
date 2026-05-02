#pragma once

#include "../chdb/QueryResult.h"

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <functional>
#include <sstream>
#include <memory>
#include <algorithm>
#include <cstring>
#include <regex>

namespace ChDB
{

// Forward declarations
struct TableDef;
struct ColumnValue;

// Represents a single value in a cell
struct ColumnValue
{
    enum Type { INT64, FLOAT64, STRING, NULL_VAL };
    Type type = NULL_VAL;
    int64_t i64 = 0;
    double f64 = 0.0;
    std::string str;

    ColumnValue() : type(NULL_VAL) {}
    explicit ColumnValue(int64_t v) : type(INT64), i64(v) {}
    explicit ColumnValue(double v) : type(FLOAT64), f64(v) {}
    explicit ColumnValue(const std::string & v) : type(STRING), str(v) {}

    std::string toString() const
    {
        switch (type)
        {
            case INT64: return std::to_string(i64);
            case FLOAT64:
            {
                std::ostringstream oss;
                oss << f64;
                return oss.str();
            }
            case STRING: return str;
            case NULL_VAL: return "NULL";
        }
        return "NULL";
    }
};

// Column definition
struct ColumnDef
{
    std::string name;
    std::string type; // "Int64", "Float64", "String"
};

// In-memory table
struct TableDef
{
    std::string name;
    std::vector<ColumnDef> columns;
    std::vector<std::vector<ColumnValue>> rows;
};

// A query result row set
struct ResultSet
{
    std::vector<std::string> column_names;
    std::vector<std::vector<ColumnValue>> rows;
};

// The embedded SQL engine - provides basic SQL support for chDB on Windows
class EmbeddedEngine
{
public:
    static EmbeddedEngine & getInstance();
    static void releaseInstance();

    // Execute a SQL query and return the result as a formatted string
    CHDB::MaterializedQueryResultPtr executeQuery(
        const std::string & query,
        const std::string & format);

    // Get the database path
    const std::string & getPath() const { return db_path; }

    // Initialize with a database path
    void initialize(const std::string & path);

    // Check if initialized
    bool isInitialized() const { return initialized; }

private:
    EmbeddedEngine() = default;

    // Allow unique_ptr to call destructor
    struct Deleter { void operator()(EmbeddedEngine * p) const { delete p; } };
    friend struct Deleter;
    ~EmbeddedEngine() = default;

    // SQL parsing and execution
    ResultSet executeSelect(const std::string & query);
    bool executeCreateTable(const std::string & query);
    bool executeInsert(const std::string & query);
    bool executeDropTable(const std::string & query);
    ResultSet executeShowTables();
    ResultSet executeDescribe(const std::string & table_name);

    // Format result set to output string
    std::string formatResult(const ResultSet & rs, const std::string & format);
    std::string formatCSV(const ResultSet & rs);
    std::string formatTSV(const ResultSet & rs);
    std::string formatJSON(const ResultSet & rs);
    std::string formatPretty(const ResultSet & rs);

    // Helper: trim whitespace
    static std::string trim(const std::string & s);
    // Helper: to uppercase
    static std::string toUpper(const std::string & s);
    // Helper: parse expression list from SELECT
    static std::vector<std::string> splitComma(const std::string & s);
    // Helper: evaluate a simple expression (literal, column ref, function)
    ColumnValue evaluateExpression(const std::string & expr, const ResultSet * context = nullptr, size_t row_idx = 0);

    std::unordered_map<std::string, TableDef> tables;
    std::string db_path;
    bool initialized = false;
    std::mutex engine_mutex;

    static std::unique_ptr<EmbeddedEngine, Deleter> instance;
    static std::mutex instance_mutex;
};

} // namespace ChDB
