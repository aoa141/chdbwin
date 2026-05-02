using System.Runtime.InteropServices;
using System.Text;

namespace ChDb;

/// <summary>
/// Represents the result of a chDB query.
/// Wraps the native chdb_result handle and provides safe access to result data.
/// </summary>
public sealed class ChDbResult : IDisposable
{
    private IntPtr _handle;
    private bool _disposed;

    internal ChDbResult(IntPtr handle)
    {
        if (handle == IntPtr.Zero)
            throw new ChDbException("Query returned null result handle");
        _handle = handle;

        // Check for error immediately
        var errorPtr = NativeMethods.chdb_result_error(_handle);
        if (errorPtr != IntPtr.Zero)
        {
            string error = Marshal.PtrToStringUTF8(errorPtr) ?? "Unknown error";
            // Don't throw yet - store it so caller can check
            ErrorMessage = error;
        }
    }

    /// <summary>
    /// Gets the error message, if any. Null if query succeeded.
    /// </summary>
    public string? ErrorMessage { get; }

    /// <summary>
    /// Returns true if the query produced an error.
    /// </summary>
    public bool HasError => ErrorMessage != null;

    /// <summary>
    /// Throws a ChDbException if the result contains an error.
    /// </summary>
    public ChDbResult ThrowIfError()
    {
        if (HasError)
            throw new ChDbException(ErrorMessage!);
        return this;
    }

    /// <summary>
    /// Gets the raw result data as a byte span.
    /// </summary>
    public ReadOnlySpan<byte> GetBuffer()
    {
        ThrowIfDisposed();
        var ptr = NativeMethods.chdb_result_buffer(_handle);
        var len = (int)NativeMethods.chdb_result_length(_handle);
        if (ptr == IntPtr.Zero || len == 0)
            return ReadOnlySpan<byte>.Empty;
        unsafe
        {
            return new ReadOnlySpan<byte>((void*)ptr, len);
        }
    }

    /// <summary>
    /// Gets the result data as a UTF-8 string.
    /// </summary>
    public string GetString()
    {
        var buffer = GetBuffer();
        if (buffer.IsEmpty)
            return string.Empty;
        return Encoding.UTF8.GetString(buffer);
    }

    /// <summary>
    /// Gets the length of the result data in bytes.
    /// </summary>
    public long Length
    {
        get
        {
            ThrowIfDisposed();
            return (long)NativeMethods.chdb_result_length(_handle);
        }
    }

    /// <summary>
    /// Gets the query execution elapsed time in seconds.
    /// </summary>
    public double Elapsed
    {
        get
        {
            ThrowIfDisposed();
            return NativeMethods.chdb_result_elapsed(_handle);
        }
    }

    /// <summary>
    /// Gets the number of rows in the result.
    /// </summary>
    public ulong RowsRead
    {
        get
        {
            ThrowIfDisposed();
            return NativeMethods.chdb_result_rows_read(_handle);
        }
    }

    /// <summary>
    /// Gets the number of bytes in the result.
    /// </summary>
    public ulong BytesRead
    {
        get
        {
            ThrowIfDisposed();
            return NativeMethods.chdb_result_bytes_read(_handle);
        }
    }

    /// <summary>
    /// Gets the number of rows read from storage.
    /// </summary>
    public ulong StorageRowsRead
    {
        get
        {
            ThrowIfDisposed();
            return NativeMethods.chdb_result_storage_rows_read(_handle);
        }
    }

    /// <summary>
    /// Gets the number of bytes read from storage.
    /// </summary>
    public ulong StorageBytesRead
    {
        get
        {
            ThrowIfDisposed();
            return NativeMethods.chdb_result_storage_bytes_read(_handle);
        }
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
                NativeMethods.chdb_destroy_query_result(_handle);
                _handle = IntPtr.Zero;
            }
        }
    }
}
