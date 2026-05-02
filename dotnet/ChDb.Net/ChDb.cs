using System.Runtime.InteropServices;

namespace ChDb;

/// <summary>
/// Static helper class for one-shot chDB queries without managing a connection.
/// </summary>
public static class ChDbEngine
{
    /// <summary>
    /// Executes a query using command-line style arguments.
    /// This creates a temporary session for each call.
    /// </summary>
    /// <param name="args">Command-line arguments (e.g., "--query=SELECT 1", "--output-format=CSV")</param>
    /// <returns>Query result.</returns>
    public static ChDbResult QueryCommandLine(params string[] args)
    {
        int argc = args.Length;
        var argvPtrs = new IntPtr[argc + 1];

        try
        {
            for (int i = 0; i < argc; i++)
                argvPtrs[i] = Marshal.StringToHGlobalAnsi(args[i]);
            argvPtrs[argc] = IntPtr.Zero;

            var argvHandle = GCHandle.Alloc(argvPtrs, GCHandleType.Pinned);
            IntPtr resultHandle;
            try
            {
                resultHandle = NativeMethods.chdb_query_cmdline(argc, argvHandle.AddrOfPinnedObject());
            }
            finally
            {
                argvHandle.Free();
            }

            return new ChDbResult(resultHandle);
        }
        finally
        {
            for (int i = 0; i < argc; i++)
            {
                if (argvPtrs[i] != IntPtr.Zero)
                    Marshal.FreeHGlobal(argvPtrs[i]);
            }
        }
    }

    /// <summary>
    /// Returns the native library version string.
    /// </summary>
    public static string Version
    {
        get
        {
            var ptr = NativeMethods.chdb_version();
            return Marshal.PtrToStringUTF8(ptr) ?? "unknown";
        }
    }
}
