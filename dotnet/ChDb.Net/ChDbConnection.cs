using System.Runtime.InteropServices;
using System.Text;

namespace ChDb;

/// <summary>
/// Represents a connection to the chDB embedded database engine.
/// Only one active connection per process is supported.
/// </summary>
public sealed class ChDbConnection : IDisposable
{
    private IntPtr _handle;
    private bool _disposed;

    /// <summary>
    /// Creates a new chDB connection with the specified database path.
    /// </summary>
    /// <param name="path">Database path. Use ":memory:" for in-memory database.</param>
    public ChDbConnection(string path = ":memory:")
    {
        var args = new[] { "chdb", $"--path={path}" };
        Connect(args);
    }

    /// <summary>
    /// Creates a new chDB connection with custom arguments.
    /// </summary>
    /// <param name="args">Command-line style arguments for the chDB engine.</param>
    public ChDbConnection(string[] args)
    {
        Connect(args);
    }

    private void Connect(string[] args)
    {
        int argc = args.Length;
        var argvPtrs = new IntPtr[argc + 1]; // null-terminated

        try
        {
            for (int i = 0; i < argc; i++)
                argvPtrs[i] = Marshal.StringToHGlobalAnsi(args[i]);
            argvPtrs[argc] = IntPtr.Zero;

            var argvHandle = GCHandle.Alloc(argvPtrs, GCHandleType.Pinned);
            try
            {
                _handle = NativeMethods.chdb_connect(argc, argvHandle.AddrOfPinnedObject());
            }
            finally
            {
                argvHandle.Free();
            }
        }
        finally
        {
            for (int i = 0; i < argc; i++)
            {
                if (argvPtrs[i] != IntPtr.Zero)
                    Marshal.FreeHGlobal(argvPtrs[i]);
            }
        }

        if (_handle == IntPtr.Zero)
            throw new ChDbException("Failed to create chDB connection");
    }

    /// <summary>
    /// Executes a SQL query and returns the result.
    /// </summary>
    /// <param name="query">SQL query string.</param>
    /// <param name="format">Output format (CSV, TSV, JSON, Pretty). Default: CSV.</param>
    /// <returns>Query result containing the output data.</returns>
    public ChDbResult Query(string query, string format = "CSV")
    {
        ThrowIfDisposed();

        // The native API expects chdb_connection (which is chdb_connection_*),
        // and chdb_connect returns chdb_connection* (pointer to pointer).
        // We need to read the inner pointer.
        IntPtr conn = Marshal.ReadIntPtr(_handle);
        var resultHandle = NativeMethods.chdb_query(conn, query, format);
        return new ChDbResult(resultHandle);
    }

    /// <summary>
    /// Executes a SQL query and returns the result as a string.
    /// Throws on error.
    /// </summary>
    public string QueryString(string query, string format = "CSV")
    {
        using var result = Query(query, format);
        result.ThrowIfError();
        return result.GetString();
    }

    private void ThrowIfDisposed()
    {
        ObjectDisposedException.ThrowIf(_disposed, this);
    }

    public void Dispose()
    {
        if (!_disposed)
        {
            _disposed = true;
            if (_handle != IntPtr.Zero)
            {
                NativeMethods.chdb_close_conn(_handle);
                _handle = IntPtr.Zero;
            }
        }
    }
}
