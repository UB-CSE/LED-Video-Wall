// Entry point for the CEF helper app bundles (renderer, GPU, ...) on macOS.
// CEF requires sub-processes to run from separate helper executables on macOS,
// see https://chromiumembedded.github.io/cef/general_usage#macos

#include "include/cef_app.h"
#include "include/cef_sandbox_mac.h"
#include "include/wrapper/cef_library_loader.h"

int main(int argc, char *argv[]) {
  // Initialize the macOS sandbox for this helper process.
  CefScopedSandboxContext sandboxContext;
  if (!sandboxContext.Initialize(argc, argv)) {
    return 1;
  }

  // Load the CEF framework library at runtime instead of linking directly as
  // required by the macOS sandbox implementation.
  CefScopedLibraryLoader libraryLoader;
  if (!libraryLoader.LoadInHelper()) {
    return 1;
  }

  CefMainArgs mainArgs(argc, argv);
  return CefExecuteProcess(mainArgs, nullptr, nullptr);
}
