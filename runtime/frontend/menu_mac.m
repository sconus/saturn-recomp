/* The menu bar of the front end (macOS). See frontend.h and
 * plans/11-macos-app.md.
 *
 * Adds Disc, View, Sound, State and Capture menus to the menu bar SDL makes. An item only
 * pushes an SDL event with its command; the front end handles it the
 * same way as the item's key.
 */
#import <Cocoa/Cocoa.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include "frontend.h"

static unsigned g_event;

@interface FeMenuTarget : NSObject
- (void)perform:(id)sender;
@end

@implementation FeMenuTarget
- (void)perform:(id)sender
{
    SDL_Event e;
    SDL_zero(e);
    e.type = g_event;
    e.user.code = (Sint32)[(NSMenuItem *)sender tag];
    SDL_PushEvent(&e);
}
@end

static FeMenuTarget *g_target;
static NSMutableArray *g_items;          /* NSMenuItem, in fe_menu_items order */

static NSString *key_equivalent(const char *key)
{
    unichar c;
    if (!key[0]) return @"";
    if (!strcmp(key, "Up")) c = NSUpArrowFunctionKey;
    else if (!strcmp(key, "Down")) c = NSDownArrowFunctionKey;
    else if (!strcmp(key, "Return")) c = '\r';
    else c = (unichar)(key[0] >= 'A' && key[0] <= 'Z' ? key[0] - 'A' + 'a' : key[0]);
    return [NSString stringWithCharacters:&c length:1];
}

void fe_menu_install(unsigned event_type)
{
    @autoreleasepool {
        g_event = event_type;
        if (g_target) return;
        g_target = [FeMenuTarget new];
        g_items = [NSMutableArray new];
        NSApplication *app = [NSApplication sharedApplication];
        NSMenu *bar = [app mainMenu];
        if (!bar) { bar = [NSMenu new]; [app setMainMenu:bar]; }
        NSInteger at = [bar numberOfItems] > 0 ? 1 : 0;      /* after the application menu */
        NSMenu *cur = nil;
        const char *cur_name = "";
        for (int i = 0; i < fe_menu_count; i++) {
            const FeMenuItem *m = &fe_menu_items[i];
            if (!cur || strcmp(cur_name, m->menu)) {
                NSString *name = [NSString stringWithUTF8String:m->menu];
                cur = [[NSMenu alloc] initWithTitle:name];
                NSMenuItem *top = [[NSMenuItem alloc] initWithTitle:name action:nil keyEquivalent:@""];
                [top setSubmenu:cur];
                [bar insertItem:top atIndex:at++];
                cur_name = m->menu;
            }
            NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:[NSString stringWithUTF8String:m->title]
                                                        action:@selector(perform:)
                                                 keyEquivalent:key_equivalent(m->key)];
            NSEventModifierFlags mods = 0;
            if (m->mods & FE_MOD_CMD) mods |= NSEventModifierFlagCommand;
            if (m->mods & FE_MOD_CTRL) mods |= NSEventModifierFlagControl;
            if (m->mods & FE_MOD_SHIFT) mods |= NSEventModifierFlagShift;
            [it setKeyEquivalentModifierMask:mods];
            [it setTarget:g_target];
            [it setTag:m->cmd];
            [cur addItem:it];
            [g_items addObject:it];
        }
    }
}

int fe_menu_dump(void)
{
    int n = 0;
    @autoreleasepool {
        NSMenu *bar = [[NSApplication sharedApplication] mainMenu];
        for (NSMenuItem *top in [bar itemArray]) {
            for (NSMenuItem *it in [[top submenu] itemArray]) {
                if ([it target] != g_target) continue;
                NSEventModifierFlags m = [it keyEquivalentModifierMask];
                NSString *k = [it keyEquivalent];
                unichar ch = [k length] ? [k characterAtIndex:0] : 0;
                const char *key = !ch ? "(none)" : ch == NSUpArrowFunctionKey ? "up" :
                                  ch == NSDownArrowFunctionKey ? "down" :
                                  ch == '\r' ? "return" : [k UTF8String];
                printf("MENU %s > %s  key=%s%s%s%s  cmd=%ld\n", [[top title] UTF8String], [[it title] UTF8String],
                       ch && (m & NSEventModifierFlagControl) ? "ctrl+" : "", ch && (m & NSEventModifierFlagShift) ? "shift+" : "",
                       ch && (m & NSEventModifierFlagCommand) ? "cmd+" : "", key, (long)[it tag]);
                n++;
            }
        }
    }
    fflush(stdout);
    return n;
}

int fe_menu_perform(const char *title)
{
    @autoreleasepool {
        NSString *t = [NSString stringWithUTF8String:title];
        for (NSMenuItem *it in g_items) {
            if (![[it title] isEqualToString:t]) continue;
            NSMenu *m = [it menu];
            [m performActionForItemAtIndex:[m indexOfItem:it]];
            return 0;
        }
    }
    return -1;
}

void fe_menu_state(const FeSettings *s)
{
    @autoreleasepool {
        for (NSMenuItem *it in g_items) {
            NSInteger c = [it tag], on = 0;
            if (c >= FE_CMD_SCALE1 && c <= FE_CMD_SCALE4) on = s->scale == (int)(c - FE_CMD_SCALE1 + 1);
            else if (c == FE_CMD_SCALE5 || c == FE_CMD_SCALE6) on = s->scale == (int)(c - FE_CMD_SCALE5 + 5);
            else if (c >= FE_CMD_SHARP && c <= FE_CMD_STRETCH) on = s->scaling == (int)(c - FE_CMD_SHARP);
            else if (c == FE_CMD_SQUARE || c == FE_CMD_43) on = s->shape == (int)(c - FE_CMD_SQUARE);
            else if (c >= FE_CMD_NO_FILTER && c <= FE_CMD_CRT) on = s->filter == (int)(c - FE_CMD_NO_FILTER);
            else if (c >= FE_CMD_POLY1 && c <= FE_CMD_POLY4) on = s->polygons == (int)(c - FE_CMD_POLY1 + 1);
            else if (c == FE_CMD_FULLSCREEN) on = s->fullscreen;
            else if (c == FE_CMD_MUTE) on = s->mute;
            else if (c >= FE_CMD_SLOT1 && c <= FE_CMD_SLOT4) on = s->slot == (int)(c - FE_CMD_SLOT1 + 1);
            else if (c == FE_CMD_REWIND) on = s->rewind;
            else if (c == FE_CMD_FPS) on = s->fps;
            else continue;
            [it setState:on ? NSControlStateValueOn : NSControlStateValueOff];
        }
    }
}

/* plans/16-record-screenshots.md: Record Movie is ticked while recording */
void fe_menu_rec(int on)
{
    @autoreleasepool {
        for (NSMenuItem *it in g_items)
            if ([it tag] == FE_CMD_RECORD) [it setState:on ? NSControlStateValueOn : NSControlStateValueOff];
    }
}

/* Show Recordings Folder */
void fe_reveal(const char *dir)
{
    @autoreleasepool {
        [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:dir] isDirectory:YES]];
    }
}
