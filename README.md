# UNO - Two Players (Build Checkpoint)

A two-player, pass-and-play desktop implementation of UNO written in C++ using the native Windows GDI API (`<windows.h>`). Players take turns matching colors on the discard pile, drawing cards when unable to play, and racing to empty their hand first.

## Contributors

* Julian
* Edgar

## Project Overview & Features

* **Turn-Based Pass-and-Play:** Includes a `"Ready"` transition screen (`hidden = true`) between turns to conceal the active player's hand on a shared screen.
* **Core UNO Gameplay:**
  * Initializes a 40-card deck (10 cards each of Red, Blue, Green, and Yellow) shuffled with `std::mt19937`.
  * Deals 3 cards to each player (`Draw: 33` remaining after dealing 6 cards and placing 1 card on the discard pile).
  * Enforces color-matching rules against the top card of `discardPile`. If a player has no match, they can draw once (`drewCard = true`), and if they still have no matching color, they are allowed to play any color in their hand.
  * Automatically recycles the discard pile (keeping the top card) back into `drawPile` and reshuffles whenever `drawPile` runs empty.
* **Win Condition & Reset:** Detects when `current->hand.empty()` is reached (`"Player 1 WINS!"` / `"Player 2 WINS!"`) and includes a **Shuffle / Restart** button to reset the game state at any time.

## Data Structures Used

1. **Circular doubly linked list** - Store between two and four players and manage the order of their turns.
2. **Lists** - A circular doubly linked list stores both players and switches turns. A vector stores each player’s cards. 
3. **Stack** - Two stacks store the draw pile and discard pile. Cards are pushed and popped from the top. 
4. **Hash table** - Store and retrieve card color information and properties. 
5. **Tree** - Implement a decision tree that determines what action a bot should take. 
6. **Graph** - Represent valid transitions between game states, such as playing, drawing, ending a turn and winning.

## How to Build and Run

### Prerequisites
* Windows OS (uses Win32 API / GDI: `user32.lib` and `gdi32.lib`)
* A C++11 (or newer) compiler such as **MSVC (Visual Studio)** or **MinGW-w64 (`g++`)**

### Clone & Compile

```bash
git clone <your-repo-url>
cd <your-repo-folder>
```

**Using MinGW (`g++`):**
```bash
g++ -std=c++17 UnoGame.cpp -o UnoGame.exe -lgdi32 -luser32
./UnoGame.exe
```

**Using Visual Studio Developer Command Prompt (`cl`):**
```bash
cl /EHsc UnoGame.cpp user32.lib gdi32.lib
UnoGame.exe
```

## Sample Run / Gameplay Walkthrough

1. **Initialization (`newGame()`):** The 40-card deck is shuffled, 3 cards are dealt to Player 1 and Player 2 (`Draw: 33`), and 1 starting color is placed on the Discard Pile. The status displays `"Player 1: Click Ready"` with the **Ready** button hiding Player 1's hand.
2. **Revealing & Drawing:** Player 1 clicks **Ready** (`"Player 1's turn"`). Having no card matching the Discard Pile's color, Player 1 clicks the **UNO** draw pile (`Draw: 32`).
3. **Playing & Turn Switching:** If the drawn card matches, `"Play a matching card"` appears; if not, `"You may play any color"` appears. Once Player 1 clicks a valid card, it pushes to `discardPile`, removes from `player1.hand`, and triggers `nextTurn()` (`"Player 2: Click Ready"`).
4. **Victory:** Turns alternate until one player plays their final card (`hand.size() == 0`), setting `gameOver = true` and displaying `"Player 1 WINS!"` or `"Player 2 WINS!"`.

## Project Status
### Completed Work
* Full Win32 GDI graphical interface (`850x680` window) rendering card counts, Draw Pile, Discard Pile, status messages, and interactive hitboxes.
* Circular doubly linked list turn rotation, LIFO draw/discard stacks, and automatic discard-to-draw pile reshuffling.
* Privacy buffer (`hidden` state with **Ready** button) and game reset functionality (**Shuffle / Restart**).

### Remaining Work
* Add card values/numbers (`0-9`) and special action cards (Skip, Reverse, Draw Two, Wild, Wild Draw Four) so matching works by both color and value.
* Expand the circular doubly linked list to support 3-4 players (taking advantage of `prev` pointers for Reverse cards).
* Add an `"UNO!"` callout button and penalty rule when a player has 1 card left.
* Add bots and support 1-3 bots that can make decisions on their own.

### Known Issues

* **UI Overlap on Small Windows / High DPI:** On displays with Windows display scaling (>100%) or narrower window bounds, the **Shuffle / Restart** button at `x = 650, w = 150` can appear close to or slightly clipped at the right edge of the `850px` window.
* **Hand Overflow Beyond 20 Cards:** Player hands render in rows of 10 (`x = 40 + (i % 10) * 76`, `y = 330 + (i / 10) * 75`), meaning hands exceeding ~30 cards would render past the bottom of the `680px` window.
* **No Draw-Pile Empty Edge Case Handling:** If every single card in the 40-card deck is held in players' hands simultaneously (`drawPile.empty()` and `discardPile.size() <= 1`), clicking the draw pile sets `drewCard = true` without adding a card.
