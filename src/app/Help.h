#pragma once
#include "core/Model.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace yosegi::help
{
/** What an effect is for: what it does to a sound, and when somebody takes it. */
String effect (FxType);
/** What one of its controls does, and which way to turn it. */
String control (FxType, const String& key);
/** What a button, a control or an entry of a menu is for, by the name that stands on it. Empty when nobody has written it. */
String of (const String& name);

/** Gives something in the window its explanation, where its name alone does not say enough. */
void explain (juce::Component&, const String& text);
/** What to say about whatever lies under the mouse: its own explanation, or that of what it belongs to. */
String about (const juce::Component*);
/** The same for this one thing alone, without what lies around it. */
String own (const juce::Component&);
/** Keys are called by other names on a Mac: Cmd instead of Ctrl, and Option instead of Alt. */
String keys (const String& text);

/** Whether the bottom of the window says what is under the mouse, and whether menus say what their entries are for. Both are on until somebody switches them off, and are remembered. */
bool underMouse(); void setUnderMouse (bool); bool inMenus(); void setInMenus (bool);

/** For tests: names that an entry of a menu had and that nothing here explains. */
juce::StringArray& unexplained();
} // namespace yosegi::help
