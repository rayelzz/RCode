/* A key event's name, "cmd+alt+a" or "rightCmd": the recorder (shortcut_mac.m) and the toolbox's watcher (tools_mac.m) say
 * the same one. macOS only. */
#ifndef YC_SHORTCUT_MAC_H
#define YC_SHORTCUT_MAC_H
#import <Cocoa/Cocoa.h>
NSString *yc_shortcut_name(NSEvent *e);                       /* nil: not one (a letter with no modifier) */
NSEventModifierFlags yc_shortcut_mods(NSEvent *e);
NSEventModifierFlags yc_shortcut_bit(unsigned short code);    /* a modifier key's own flag, 0 another key */
bool yc_shortcut_ends(NSEvent *e, unsigned short code, NSEventModifierFlags mods);   /* that press is let go of */
#endif
