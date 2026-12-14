#include "SystemChoosers.h"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <optional>
#include <string>

// AppKit's Open and Save panels, run modally over the window. A Save panel adds the
// extension when the name typed lacks it and asks before replacing a file.
namespace daw_gui {
namespace {

std::optional<std::string> choose(bool saving, NSString* extension) {
  @autoreleasepool {
    NSWindow* window = [NSApp keyWindow];
    NSSavePanel* panel = saving ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
    if (UTType* type = [UTType typeWithFilenameExtension:extension])
      panel.allowedContentTypes = @[ type ];
    if (!saving) {
      NSOpenPanel* open = (NSOpenPanel*)panel;
      open.canChooseFiles = YES;
      open.canChooseDirectories = NO;
      open.allowsMultipleSelection = NO;
    }
    std::optional<std::string> chosen;
    if ([panel runModal] == NSModalResponseOK && panel.URL.isFileURL)
      chosen = std::string(panel.URL.fileSystemRepresentation);
    [window makeKeyAndOrderFront:nil];
    return chosen;
  }
}

} // namespace

FileChoosers systemChoosers() {
  return {[] { return choose(false, @"modular"); },
          [] { return choose(true, @"modular"); },
          [] { return choose(true, @"wav"); },
          [] { return choose(false, @"sf2"); }};
}

} // namespace daw_gui
