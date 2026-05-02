using System.Runtime.InteropServices;

namespace ChDb;

/// <summary>
/// P/Invoke declarations for the native libchdb.dll C API.
/// </summary>
internal static partial class NativeMethods
{
    private const string LibName = "libchdb";

    // Connection management
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_connect(int argc, IntPtr argv);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void chdb_close_conn(IntPtr conn);

    // Query execution
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_query(IntPtr conn, [MarshalAs(UnmanagedType.LPUTF8Str)] string query,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string format);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_query_n(IntPtr conn, IntPtr query, nuint queryLen,
        IntPtr format, nuint formatLen);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_query_cmdline(int argc, IntPtr argv);

    // Streaming query
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_stream_query(IntPtr conn, [MarshalAs(UnmanagedType.LPUTF8Str)] string query,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string format);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_stream_fetch_result(IntPtr conn, IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void chdb_stream_cancel_query(IntPtr conn, IntPtr result);

    // Result management
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void chdb_destroy_query_result(IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_result_buffer(IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern nuint chdb_result_length(IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern double chdb_result_elapsed(IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ulong chdb_result_rows_read(IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ulong chdb_result_bytes_read(IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ulong chdb_result_storage_rows_read(IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern ulong chdb_result_storage_bytes_read(IntPtr result);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_result_error(IntPtr result);

    // Version
    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr chdb_version();
}
