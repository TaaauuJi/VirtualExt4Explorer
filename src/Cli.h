#ifndef CLI_H
#define CLI_H

// Called from WinMain before GUI setup. Returns true when the command line
// requested CLI mode (and exitCode has been filled); false means start the GUI.
bool TryRunCli(int argc, wchar_t** argv, int& exitCode);

#endif // CLI_H
