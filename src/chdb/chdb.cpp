// chdb.cpp - Windows-compatible chDB C API implementation
// Ported from chdb-core/programs/local/chdb.cpp

#include "chdb.h"
#include "QueryResult.h"
#include "../engine/EmbeddedEngine.h"

#include <cstring>
#include <mutex>
#include <string>
#include <memory>
#include <vector>

#define CHDB_VERSION "1.0.0"

// Internal connection structure
struct chdb_conn
{
    ChDB::EmbeddedEngine * engine;
    bool connected;
};

// Module-level mutex for connection management
static std::mutex g_connection_mutex;
static chdb_conn * g_active_connection = nullptr;

// Helper: check connection validity
static bool checkConnectionValidity(chdb_conn * conn)
{
    return conn && conn->connected && conn->engine;
}

// Helper: parse --path argument from argv
static std::string parsePathFromArgs(int argc, char ** argv)
{
    for (int i = 1; i < argc; i++)
    {
        std::string arg(argv[i]);
        if (arg.substr(0, 7) == "--path=")
            return arg.substr(7);
        if (arg == "--path" && i + 1 < argc)
            return std::string(argv[i + 1]);
    }
    return ":memory:";
}

// ============== Connection API ==============

chdb_connection * chdb_connect(int argc, char ** argv)
{
    std::lock_guard<std::mutex> lock(g_connection_mutex);

    try
    {
        std::string path = parsePathFromArgs(argc, argv);

        auto & engine = ChDB::EmbeddedEngine::getInstance();
        if (!engine.isInitialized())
            engine.initialize(path);

        auto * conn = new chdb_conn();
        conn->engine = &engine;
        conn->connected = true;

        auto ** conn_ptr = new chdb_conn *(conn);
        g_active_connection = conn;

        return reinterpret_cast<chdb_connection *>(conn_ptr);
    }
    catch (...)
    {
        return nullptr;
    }
}

void chdb_close_conn(chdb_connection * conn)
{
    if (!conn || !*conn)
        return;

    std::lock_guard<std::mutex> lock(g_connection_mutex);

    auto * connection = reinterpret_cast<chdb_conn **>(conn);

    if (*connection)
    {
        (*connection)->connected = false;
        if (*connection == g_active_connection)
            g_active_connection = nullptr;
        delete *connection;
        *connection = nullptr;
    }

    delete connection;
}

// ============== Query API ==============

chdb_result * chdb_query(chdb_connection conn, const char * query, const char * format)
{
    return chdb_query_n(
        conn,
        query, query ? std::strlen(query) : 0,
        format, format ? std::strlen(format) : 0);
}

chdb_result * chdb_query_n(
    chdb_connection conn,
    const char * query, size_t query_len,
    const char * format, size_t format_len)
{
    if (!conn)
    {
        auto * result = new CHDB::MaterializedQueryResult("Unexpected null connection");
        return reinterpret_cast<chdb_result *>(result);
    }

    auto * connection = reinterpret_cast<chdb_conn *>(conn);
    if (!checkConnectionValidity(connection))
    {
        auto * result = new CHDB::MaterializedQueryResult("Invalid or closed connection");
        return reinterpret_cast<chdb_result *>(result);
    }

    try
    {
        std::string query_str(query, query_len);
        std::string format_str = format ? std::string(format, format_len) : "CSV";

        auto result = connection->engine->executeQuery(query_str, format_str);
        return reinterpret_cast<chdb_result *>(result.release());
    }
    catch (const std::exception & e)
    {
        auto * result = new CHDB::MaterializedQueryResult(std::string("Error: ") + e.what());
        return reinterpret_cast<chdb_result *>(result);
    }
    catch (...)
    {
        auto * result = new CHDB::MaterializedQueryResult("Unknown exception");
        return reinterpret_cast<chdb_result *>(result);
    }
}

chdb_result * chdb_query_cmdline(int argc, char ** argv)
{
    // Parse query and format from command line args
    std::string query;
    std::string format = "CSV";

    for (int i = 1; i < argc; i++)
    {
        std::string arg(argv[i]);
        if (arg.substr(0, 8) == "--query=" || arg.substr(0, 3) == "-q=")
        {
            size_t eq = arg.find('=');
            query = arg.substr(eq + 1);
        }
        else if ((arg == "--query" || arg == "-q") && i + 1 < argc)
        {
            query = argv[++i];
        }
        else if (arg.substr(0, 16) == "--output-format=")
        {
            format = arg.substr(16);
        }
        else if (arg == "--output-format" && i + 1 < argc)
        {
            format = argv[++i];
        }
        else if (arg.substr(0, 3) == "-f=")
        {
            format = arg.substr(3);
        }
    }

    if (query.empty())
    {
        auto * result = new CHDB::MaterializedQueryResult("No query specified");
        return reinterpret_cast<chdb_result *>(result);
    }

    // Ensure engine is initialized
    auto & engine = ChDB::EmbeddedEngine::getInstance();
    if (!engine.isInitialized())
    {
        std::string path = parsePathFromArgs(argc, argv);
        engine.initialize(path);
    }

    try
    {
        auto result = engine.executeQuery(query, format);
        return reinterpret_cast<chdb_result *>(result.release());
    }
    catch (const std::exception & e)
    {
        auto * result = new CHDB::MaterializedQueryResult(std::string("Error: ") + e.what());
        return reinterpret_cast<chdb_result *>(result);
    }
    catch (...)
    {
        auto * result = new CHDB::MaterializedQueryResult("Unknown exception");
        return reinterpret_cast<chdb_result *>(result);
    }
}

// ============== Streaming API (stub - returns materialized results) ==============

chdb_result * chdb_stream_query(chdb_connection conn, const char * query, const char * format)
{
    // On Windows, streaming is implemented as materialized for now
    return chdb_query(conn, query, format);
}

chdb_result * chdb_stream_query_n(
    chdb_connection conn,
    const char * query, size_t query_len,
    const char * format, size_t format_len)
{
    return chdb_query_n(conn, query, query_len, format, format_len);
}

chdb_result * chdb_stream_fetch_result(chdb_connection /*conn*/, chdb_result * /*result*/)
{
    // Return empty result to signal end of stream
    auto buf = std::make_unique<std::vector<char>>();
    auto * result = new CHDB::MaterializedQueryResult(std::move(buf), 0.0, 0, 0, 0, 0);
    return reinterpret_cast<chdb_result *>(result);
}

void chdb_stream_cancel_query(chdb_connection /*conn*/, chdb_result * /*result*/)
{
    // No-op for materialized results
}

// ============== Result Accessors ==============

void chdb_destroy_query_result(chdb_result * result)
{
    if (!result)
        return;
    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    delete query_result;
}

char * chdb_result_buffer(chdb_result * result)
{
    if (!result)
        return nullptr;

    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    if (query_result->getType() == CHDB::QueryResultType::RESULT_TYPE_MATERIALIZED)
    {
        auto * mat = reinterpret_cast<CHDB::MaterializedQueryResult *>(result);
        return mat->result_buffer ? mat->result_buffer->data() : nullptr;
    }
    return nullptr;
}

size_t chdb_result_length(chdb_result * result)
{
    if (!result)
        return 0;

    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    if (query_result->getType() == CHDB::QueryResultType::RESULT_TYPE_MATERIALIZED)
    {
        auto * mat = reinterpret_cast<CHDB::MaterializedQueryResult *>(result);
        return mat->result_buffer ? mat->result_buffer->size() : 0;
    }
    return 0;
}

double chdb_result_elapsed(chdb_result * result)
{
    if (!result)
        return 0.0;

    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    if (query_result->getType() == CHDB::QueryResultType::RESULT_TYPE_MATERIALIZED)
    {
        auto * mat = reinterpret_cast<CHDB::MaterializedQueryResult *>(result);
        return mat->elapsed;
    }
    return 0.0;
}

uint64_t chdb_result_rows_read(chdb_result * result)
{
    if (!result)
        return 0;

    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    if (query_result->getType() == CHDB::QueryResultType::RESULT_TYPE_MATERIALIZED)
    {
        auto * mat = reinterpret_cast<CHDB::MaterializedQueryResult *>(result);
        return mat->rows_read;
    }
    return 0;
}

uint64_t chdb_result_bytes_read(chdb_result * result)
{
    if (!result)
        return 0;

    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    if (query_result->getType() == CHDB::QueryResultType::RESULT_TYPE_MATERIALIZED)
    {
        auto * mat = reinterpret_cast<CHDB::MaterializedQueryResult *>(result);
        return mat->bytes_read;
    }
    return 0;
}

uint64_t chdb_result_storage_rows_read(chdb_result * result)
{
    if (!result)
        return 0;

    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    if (query_result->getType() == CHDB::QueryResultType::RESULT_TYPE_MATERIALIZED)
    {
        auto * mat = reinterpret_cast<CHDB::MaterializedQueryResult *>(result);
        return mat->storage_rows_read;
    }
    return 0;
}

uint64_t chdb_result_storage_bytes_read(chdb_result * result)
{
    if (!result)
        return 0;

    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    if (query_result->getType() == CHDB::QueryResultType::RESULT_TYPE_MATERIALIZED)
    {
        auto * mat = reinterpret_cast<CHDB::MaterializedQueryResult *>(result);
        return mat->storage_bytes_read;
    }
    return 0;
}

const char * chdb_result_error(chdb_result * result)
{
    if (!result)
        return nullptr;

    auto * query_result = reinterpret_cast<CHDB::QueryResult *>(result);
    if (query_result->getError().empty())
        return nullptr;

    return query_result->getError().c_str();
}

const char * chdb_version(void)
{
    return CHDB_VERSION;
}

// ============== DllMain ==============

#ifdef _WIN32
#include <Windows.h>

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    (void)hModule;
    (void)lpReserved;

    switch (ul_reason_for_call)
    {
        case DLL_PROCESS_ATTACH:
            break;
        case DLL_PROCESS_DETACH:
            ChDB::EmbeddedEngine::releaseInstance();
            break;
        case DLL_THREAD_ATTACH:
        case DLL_THREAD_DETACH:
            break;
    }
    return TRUE;
}
#endif
