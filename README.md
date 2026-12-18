# ONE - Cross-Platform Desktop Edition (Windows & macOS)

A zero-dependency desktop implementation of UNO written in C++ using native OS graphics APIs—**Win32 GDI** (`<windows.h>`) on Windows and **Cocoa / CoreGraphics** (`-framework Cocoa`) on macOS. Play pass-and-play against a friend or switch to single-player mode against an AI Bot.

## Contributors

* Julian
* Edgar

## Project Overview & Features

* **Zero-Dependency Cross-Platform Windowing:** Compiles natively on both **Windows** and **macOS** without external libraries (no SDL2 or third-party packages required). Includes preconfigured `.vscode/tasks.json` and `.vscode/launch.json` so the VS Code **Play (▶)** button works out of the box on both platforms.

* **Two Game Modes (2 Players & vs AI Bot):**
  * **Pass-and-Play (2 Players):** Includes a `"Ready"` privacy transition screen (`hidden = true`) between turns to conceal the active player's hand on a shared screen.
  * **Single-Player vs AI Bot:** Toggle between `Mode: 2 Players` and `Mode: vs AI Bot` at any time. In Bot mode, the AI uses a native OS timer (`CFRunLoopTimerCreate` on macOS, `SetTimer` on Windows) to evaluate its hand for matching colors, draw when needed, play valid cards after a 650ms thinking delay, and report the played color back to Player 1.
* **Core UNO Gameplay:**
  * Initializes a 40-card deck (10 cards each of Red, Blue, Green, and Yellow) shuffled with `std::mt19937`.
  * Deals 3 cards to each player (`Draw: 33` remaining after dealing 6 cards and placing 1 card on the discard pile).
  * Enforces color-matching rules against the top card of `discardPile`. If a player has no match, they can draw once (`drewCard = true`), and if they still have no matching color, they may play any color in their hand.
  * Automatically recycles the discard pile (keeping the top card) back into `drawPile` and reshuffles whenever `drawPile` runs empty, and safely handles the edge case where all 40 cards are held in players' hands simultaneously.
* **Responsive UI & Dynamic Hand Scaling:**
  * Top-right **Shuffle / Restart** and **Mode** buttons dynamically anchor to the window width and support High-DPI / Retina displays.
  * Player hands automatically adjust column counts and card dimensions when holding large numbers of cards (`> 30`) so cards never render off-screen.

## Data Structures Used

1. **Circular doubly linked list (`Player`)** – Connects players (`next` and `prev` pointers) to manage turn rotation and support future reverse-order mechanics.
2. **Dynamic Array (`std::vector<Card>`)** – Stores each player's hand and dynamically resizes as cards are drawn or played.
3. **Stack (`std::stack<Card>`)** – Two LIFO stacks manage the `drawPile` and `discardPile`, pushing and popping cards from the top.
4. **Lookup Table (`RGBColor[]` / `MAC_FONT[]`)** – Maps card color indices (`0–3`) to RGB values and ASCII characters to 5x7 bitmap glyphs for dependency-free rendering on macOS.
5. **Rule-Based AI Decision Logic (`executeBotTurn`)** – Evaluates valid color matches, draw conditions, and fallback plays for the computer opponent.

## How to Build and Run

### Prerequisites
* **macOS:** Xcode Command Line Tools (`xcode-select --install`) — provides `clang++` and the built-in Cocoa / CoreFoundation frameworks.
* **Windows:** MinGW-w64 (`g++`) or Visual Studio MSVC (`cl`) — uses built-in `user32.lib` and `gdi32.lib`.
* **VS Code (Optional):** Install the Microsoft **C/C++** extension to build and launch directly with the **Play (▶)** button or **F5**.

### Clone the Repository

```bash
git clone <your-repo-url>
cd UNO
