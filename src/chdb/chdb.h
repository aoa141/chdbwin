#pragma once

#ifdef __cplusplus
#include <cstddef>
#include <cstdint>
extern "C" {
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

// Windows DLL export/import macros
#ifdef _WIN32
#   ifdef CHDB_BUILD_DLL
#       define CHDB_EXPORT __declspec(dllexport)
#   else
#       define CHDB_EXPORT __declspec(dllimport)
#   endif
#else
#   define CHDB_EXPORT __attribute__((visibility("default")))
#endif

// Return state enumeration for chDB API functions
typedef enum chdb_state
{
    CHDBSuccess = 0,
    CHDBError = 1
} chdb_state;

// Opaque handle for query results.
typedef struct chdb_result_
{
    void * internal_data;
} chdb_result;

// Connection handle wrapping database session state.
typedef struct chdb_connection_
{
    void * internal_data;
} * chdb_connection;

/**
 * Creates a new chDB connection.
 * Only one active connection is allowed per process.
 *
 * @param argc Number of command-line arguments
 * @param argv Command-line arguments array (--path=<db_path> for database location)
 * @return Pointer to connection, or NULL on failure
 * @note Default path is ":memory:" if not specified
 */
CHDB_EXPORT chdb_connection * chdb_connect(int argc, char ** argv);

/**
 * Closes an existing chDB connection and cleans up resources.
 * @param conn Pointer to connection pointer to close
 */
CHDB_EXPORT void chdb_close_conn(chdb_connection * conn);

/**
 * Executes a query on the given connection.
 * @param conn Connection to execute query on
 * @param query SQL query string to execute
 * @param format Output format string (e.g., "CSV", "JSON", "TSV")
 * @return Query result structure containing output or error message
 */
CHDB_EXPORT chdb_result * chdb_query(chdb_connection conn, const char * query, const char * format);

/**
 * Executes a query with explicit length parameters (binary-safe).
 * @param conn Connection to execute query on
 * @param query SQL query string (may contain null bytes)
 * @param query_len Length of query string in bytes
 * @param format Output format string
 * @param format_len Length of format string in bytes
 * @return Query result
 */
CHDB_EXPORT chdb_result * chdb_query_n(chdb_connection conn, const char * query, size_t query_len, const char * format, size_t format_len);

/**
 * Execute a query with command-line interface
 * @param argc Argument count
 * @param argv Argument vector
 * @return Query result
 */
CHDB_EXPORT chdb_result * chdb_query_cmdline(int argc, char ** argv);

/**
 * Initializes a streaming query.
 * @param conn Connection to execute query on
 * @param query SQL query string
 * @param format Output format string
 * @return Streaming result handle
 */
CHDB_EXPORT chdb_result * chdb_stream_query(chdb_connection conn, const char * query, const char * format);

/**
 * Initializes a streaming query with explicit lengths (binary-safe).
 */
CHDB_EXPORT chdb_result *
chdb_stream_query_n(chdb_connection conn, const char * query, size_t query_len, const char * format, size_t format_len);

/**
 * Fetches next chunk of streaming results.
 * @param conn Active connection handle
 * @param result Streaming result handle
 * @return Materialized result chunk; empty result when stream ends
 */
CHDB_EXPORT chdb_result * chdb_stream_fetch_result(chdb_connection conn, chdb_result * result);

/**
 * Cancels an ongoing streaming query.
 * @param conn Active connection handle
 * @param result Streaming result handle to cancel
 */
CHDB_EXPORT void chdb_stream_cancel_query(chdb_connection conn, chdb_result * result);

/**
 * Destroys a query result and releases all associated resources.
 * @param result The result handle to destroy
 */
CHDB_EXPORT void chdb_destroy_query_result(chdb_result * result);

/**
 * Gets pointer to the result data buffer.
 * @param result The query result handle
 * @return Pointer to the result data, or NULL
 */
CHDB_EXPORT char * chdb_result_buffer(chdb_result * result);

/**
 * Gets the length of the result data.
 * @param result The query result handle
 * @return Size of result data in bytes
 */
CHDB_EXPORT size_t chdb_result_length(chdb_result * result);

/**
 * Gets query execution time.
 * @param result The query result handle
 * @return Elapsed time in seconds
 */
CHDB_EXPORT double chdb_result_elapsed(chdb_result * result);

/**
 * Gets total rows in query result.
 * @param result The query result handle
 * @return Number of rows in result set
 */
CHDB_EXPORT uint64_t chdb_result_rows_read(chdb_result * result);

/**
 * Gets the total bytes in the result set.
 * @param result The query result handle
 * @return Number of bytes in result
 */
CHDB_EXPORT uint64_t chdb_result_bytes_read(chdb_result * result);

/**
 * Gets rows read from storage engine.
 */
CHDB_EXPORT uint64_t chdb_result_storage_rows_read(chdb_result * result);

/**
 * Gets bytes read from storage engine.
 */
CHDB_EXPORT uint64_t chdb_result_storage_bytes_read(chdb_result * result);

/**
 * Retrieves error message from query execution.
 * @param result The query result handle
 * @return Null-terminated error description, NULL if no error
 */
CHDB_EXPORT const char * chdb_result_error(chdb_result * result);

/**
 * Returns the chDB library version string.
 * @return Version string (e.g., "1.0.0")
 */
CHDB_EXPORT const char * chdb_version(void);

#ifdef __cplusplus
}
#endif
