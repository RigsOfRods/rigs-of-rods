/*
    This source file is part of Rigs of Rods
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2013-2026 Petr Ohlidal

    For more information, see http://www.rigsofrods.org/

    Rigs of Rods is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License version 3, as
    published by the Free Software Foundation.

    Rigs of Rods is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Rigs of Rods. If not, see <http://www.gnu.org/licenses/>.
*/

/// @file MacOSWindow.mm
/// @brief This file is compiled only on macOS. Bits of it are copied from OgreBites' CocoaWindow.mm, 
//         which is part of OGRE 14. Until we move to SDL, we need to do this ourselves.

#include "PlatformUtils.h"

#import <Cocoa/Cocoa.h>

static bool g_macos_close_requested = false;

@interface RoRWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation RoRWindowDelegate
- (BOOL)windowShouldClose:(NSWindow*)sender
{
    g_macos_close_requested = true;
    return NO; // The game shuts down via its own message queue.
}
@end

namespace RoR {

void* MacOS_CreateWindow(int width_px, int height_px, const char* title)
{
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp finishLaunching];

    // OGRE reports sizes in pixels; Cocoa wants points.
    const CGFloat scale = [[NSScreen mainScreen] backingScaleFactor];
    NSRect rect = NSMakeRect(0, 0, width_px / scale, height_px / scale);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                            | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;

    NSWindow* window = [[NSWindow alloc] initWithContentRect:rect
                                                   styleMask:style
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    [window setTitle:[NSString stringWithUTF8String:title]];
    [window setDelegate:[[RoRWindowDelegate alloc] init]];
    [window setAcceptsMouseMovedEvents:YES];
    [window setReleasedWhenClosed:NO];
    [window center];
    [window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];

    return (__bridge void*)window;
}

bool MacOS_PumpEvents()
{
    @autoreleasepool
    {
        NSEvent* event;
        while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                           untilDate:nil
                                              inMode:NSDefaultRunLoopMode
                                             dequeue:YES]) != nil)
        {
            [NSApp sendEvent:event];
        }
    }
    const bool close_requested = g_macos_close_requested;
    g_macos_close_requested = false;
    return close_requested;
}

} // namespace RoR
