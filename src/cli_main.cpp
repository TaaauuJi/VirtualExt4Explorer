// Console front-end for the CLI mode. Built as VirtualExt4ExplorerCLI.exe
// without the GUI manifest, so it can be awaited and its output captured in
// scripts. Shares all CLI/backend code with the GUI EXE.
#include <windows.h>

#include <cstdio>

#include "Cli.h"

int main() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int rc = 0;
    bool handled = argv ? TryRunCli(argc, argv, rc) : false;
    if (argv) LocalFree(argv);
    if (!handled) {
        wprintf(L"VirtualExt4ExplorerCLI.exe: use --help for usage.\n");
        return 1;
    }
    return rc;
}
