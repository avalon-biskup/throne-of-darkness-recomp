/* The controller's buttons and what they can do: one list for the game (pad.c), the launchers (also in Swift) and tools/buttons.py. */
#pragma once
/* X(name in controller.txt, what it does at first, SDL's button or trigger, note in controller.txt, its name on Xbox, PlayStation and Nintendo controllers) */
#define PAD_BUTTONS(X) \
    X("a", "click", SDL_GAMEPAD_BUTTON_SOUTH, "A (Xbox), Cross (PlayStation), B (Switch)", "A", "Cross", "B") \
    X("b", "Escape", SDL_GAMEPAD_BUTTON_EAST, "B, Circle, A: closes a panel, or opens the menu", "B", "Circle", "A") \
    X("x", "right click", SDL_GAMEPAD_BUTTON_WEST, "X, Square, Y: spells and special attacks", "X", "Square", "Y") \
    X("y", "I", SDL_GAMEPAD_BUTTON_NORTH, "Y, Triangle, X: inventory", "Y", "Triangle", "X") \
    X("leftbumper", "Shift", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "stand still to attack", "LB", "L1", "L") \
    X("rightbumper", "Space", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "next samurai", "RB", "R1", "R") \
    X("lefttrigger", "1", -1 - SDL_GAMEPAD_AXIS_LEFT_TRIGGER, "first potion", "LT", "L2", "ZL") \
    X("righttrigger", "2", -1 - SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, "second potion", "RT", "R2", "ZR") \
    X("leftstick", "F", SDL_GAMEPAD_BUTTON_LEFT_STICK, "pressing the left stick: change formation", "Left stick press", "L3", "Left stick press") \
    X("rightstick", "Alt", SDL_GAMEPAD_BUTTON_RIGHT_STICK, "pressing the right stick: names of the things on the ground", "Right stick press", "R3", "Right stick press") \
    X("up", "M", SDL_GAMEPAD_BUTTON_DPAD_UP, "map", "D-pad up", "D-pad up", "D-pad up") \
    X("right", "C", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "character", "D-pad right", "D-pad right", "D-pad right") \
    X("down", "S", SDL_GAMEPAD_BUTTON_DPAD_DOWN, "spells", "D-pad down", "D-pad down", "D-pad down") \
    X("left", "Q", SDL_GAMEPAD_BUTTON_DPAD_LEFT, "quests", "D-pad left", "D-pad left", "D-pad left") \
    X("start", "Escape", SDL_GAMEPAD_BUTTON_START, "Menu, Options, +: the game's menu", "Menu", "Options", "Plus") \
    X("back", "T", SDL_GAMEPAD_BUTTON_BACK, "View, Create, -: tactics", "View", "Create / Share", "Minus") \
    X("paddle1", "X", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "extra buttons on the back (Steam Deck, Elite)", "Back, upper right", "Back, upper right", "Back, upper right") \
    X("paddle2", "R", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, 0, "Back, upper left", "Back, upper left", "Back, upper left") \
    X("paddle3", "3", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, 0, "Back, lower right", "Back, lower right", "Back, lower right") \
    X("paddle4", "4", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, 0, "Back, lower left", "Back, lower left", "Back, lower left")
/* X(value in controller.txt, what the launchers call it) */
#define PAD_ACTIONS(X) \
    X("none", "Nothing") \
    X("click", "Click: walk, attack") \
    X("right click", "Right click: spells") \
    X("Shift", "Stand still to attack") \
    X("Alt", "Show items on ground") \
    X("Space", "Next samurai") \
    X("F1", "Samurai 1") \
    X("F2", "Samurai 2") \
    X("F3", "Samurai 3") \
    X("F4", "Samurai 4") \
    X("1", "Potion 1") \
    X("2", "Potion 2") \
    X("3", "Potion 3") \
    X("4", "Potion 4") \
    X("X", "Switch weapons") \
    X("F", "Change formation") \
    X("R", "Retreat") \
    X("I", "Inventory") \
    X("C", "Character") \
    X("S", "Spells") \
    X("Q", "Quests") \
    X("M", "Map") \
    X("T", "Tactics") \
    X("D", "Daimyo") \
    X("B", "Blacksmith") \
    X("P", "Priest") \
    X("7", "Quick save") \
    X("0", "Quick load") \
    X("Escape", "Close panel / menu")

#define PAD_COUNT(...) + 1
enum { pad_button_count = 0 PAD_BUTTONS(PAD_COUNT), pad_action_count = 0 PAD_ACTIONS(PAD_COUNT) };
/* what: 0 name, 1 first value, 2 to 4 its name on Xbox, PlayStation and Nintendo controllers */
static inline const char *pad_button_text(int button, int what) {
#define PAD_TEXT(name, first, sdl, note, xbox, playstation, nintendo) {name, first, xbox, playstation, nintendo},
    static const char *const t[][5] = {PAD_BUTTONS(PAD_TEXT)};
    return t[button][what];
}
/* what: 0 value, 1 label */
static inline const char *pad_action_text(int action, int what) {
#define PAD_ACTION(value, label) {value, label},
    static const char *const t[][2] = {PAD_ACTIONS(PAD_ACTION)};
    return t[action][what];
}
