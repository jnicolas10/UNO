#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cctype>
#include <iostream>
#include <random>
#include <stack>
#include <string>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
    #define NOMINMAX
    #include <windows.h>
    #pragma comment(lib, "user32.lib")
    #pragma comment(lib, "gdi32.lib")
#elif defined(__APPLE__)
    #include <objc/message.h>
    #include <objc/runtime.h>
    #include <CoreGraphics/CoreGraphics.h>
    #include <CoreFoundation/CoreFoundation.h>
#endif

using namespace std;

// ==========================================
// 1. CROSS-PLATFORM GAME STATE & LOGIC
// ==========================================

struct RGBColor {
    uint8_t r, g, b;
};

// A card contains one color and one number. No special cards are used.
struct Card {
    int color; // 0: Red, 1: Blue, 2: Green, 3: Yellow
    int number; // 0 through 9
};

// A card is playable if either its color or its number matches the pile.
bool matchesCard(const Card& a, const Card& b) {
    return a.color == b.color || a.number == b.number;
}

struct Player {
    string name;
    vector<Card> hand; // Array-based list of cards in the player's hand.
    // Hash tables make color and number lookups average O(1).
    unordered_map<int, int> colorCounts;
    unordered_map<int, int> numberCounts;
    bool isBot = false;
    // Links form a circular doubly linked list for player rotation.
    Player* next = nullptr;
    Player* prev = nullptr;

    // Keep the hand and both hash tables synchronized when a card is drawn.
    void addCard(Card card) {
        hand.push_back(card);
        colorCounts[card.color]++;
        numberCounts[card.number]++;
    }

    // Remove the card and erase counts that reach zero.
    void removeCard(int index) {
        Card card = hand[index];
        auto colorIt = colorCounts.find(card.color);
        if (--colorIt->second == 0) {
            colorCounts.erase(colorIt);
        }
        auto numberIt = numberCounts.find(card.number);
        if (--numberIt->second == 0) {
            numberCounts.erase(numberIt);
        }
        hand.erase(hand.begin() + index);
    }

    // Reset all hand data when a new game begins.
    void clearHand() {
        hand.clear();
        colorCounts.clear();
        numberCounts.clear();
    }

    bool hasColor(int color) const {
        auto it = colorCounts.find(color);
        return it != colorCounts.end() && it->second > 0;
    }

    bool hasNumber(int number) const {
        auto it = numberCounts.find(number);
        return it != numberCounts.end() && it->second > 0;
    }
};

Player player1;
Player player2;
Player* current = nullptr;

// Stacks use LIFO order. Only the top card can be drawn or discarded.
stack<Card> drawPile;
stack<Card> discardPile;

mt19937 rng(random_device{}());

bool gameOver = false;
bool hidden = true;
bool drewCard = false;
bool vsBotMode = false;
bool menuOpen = true; // The game starts on the mode-selection menu.
bool botPending = false;
chrono::steady_clock::time_point botExecuteTime;

string message;

// Graph: each vertex is a game state; each directed edge is a legal transition.
enum class GameState {
    Ready, HumanTurn, HumanAfterDraw, BotTurn, BotAfterDraw, Won, Count
};

class GameStateGraph {
    vector<vector<GameState>> adjacency; // Directed graph stored as an adjacency list.
    GameState state = GameState::Ready;

    static size_t index(GameState s) {
        return static_cast<size_t>(s);
    }

    void addEdge(GameState from, GameState to) {
        adjacency[index(from)].push_back(to);
    }

public:
    // Construct the allowed game-state transitions.
    GameStateGraph() : adjacency(index(GameState::Count)) {
        addEdge(GameState::Ready, GameState::HumanTurn);
        addEdge(GameState::HumanTurn, GameState::HumanAfterDraw);
        addEdge(GameState::BotTurn, GameState::BotAfterDraw);

        for (GameState from : {GameState::HumanTurn, GameState::HumanAfterDraw,
                               GameState::BotTurn, GameState::BotAfterDraw}) {
            addEdge(from, GameState::Ready);
            addEdge(from, GameState::BotTurn);
            addEdge(from, GameState::Won);
        }
    }

    GameState currentState() const {
        return state;
    }

    bool canTransition(GameState to) const {
        const auto& neighbors = adjacency[index(state)];
        return find(neighbors.begin(), neighbors.end(), to) != neighbors.end();
    }

    // Reject an action if there is no edge to its destination state.
    bool transition(GameState to) {
        if (!canTransition(to)) return false;
        state = to;
        return true;
    }

    void reset() {
        state = GameState::Ready;
    }
};

GameStateGraph gameGraph;

// Derive the display and gameplay flags from the current graph state.
void syncGameFlags() {
    GameState state = gameGraph.currentState();
    hidden = state == GameState::Ready;
    gameOver = state == GameState::Won;
    drewCard = state == GameState::HumanAfterDraw ||
               state == GameState::BotAfterDraw;
}

void changeState(GameState next) {
    if (!gameGraph.transition(next)) {
        throw logic_error("Invalid game-state transition");
    }
    syncGameFlags();
}

RGBColor paletteColors[] = {
    {220, 40, 40},   // Red
    {40, 90, 220},   // Blue
    {40, 170, 70},   // Green
    {240, 200, 30}   // Yellow
};

bool clicked(int mx, int my, int x, int y, int w, int h) {
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

// Shuffle an array-based deck before putting the cards onto the draw stack.
void shuffleDeck(vector<Card>& deck) {
    shuffle(deck.begin(), deck.end(), rng);
}

bool drawCard(Player* player) {
    // Recycle the discard pile if the draw pile runs out; keep the top card.
    if (drawPile.empty() && discardPile.size() > 1) {
        Card top = discardPile.top();
        discardPile.pop();

        vector<Card> deck;
        while (!discardPile.empty()) {
            deck.push_back(discardPile.top());
            discardPile.pop();
        }

        shuffleDeck(deck);
        for (Card card : deck) {
            drawPile.push(card);
        }
        discardPile.push(top);
    }

    if (!drawPile.empty()) {
        player->addCard(drawPile.top());
        drawPile.pop();
        return true;
    }
    return false;
}

// Query the player's hash tables instead of scanning the entire hand.
bool hasMatch(Player* p = current) {
    if (discardPile.empty()) return true;
    const Card& top = discardPile.top();
    return p != nullptr &&
           (p->hasColor(top.color) || p->hasNumber(top.number));
}

// Follow the circular list to the next player and schedule the bot if needed.
void nextTurn() {
    Player* next = current->next;
    changeState(next->isBot ? GameState::BotTurn : GameState::Ready);
    current = next;

    if (current->isBot) {
        message = "Bot is thinking...";
        botPending = true;
        botExecuteTime = chrono::steady_clock::now() + chrono::milliseconds(650);
    } else {
        botPending = false;
        message = current->name + ": Click Ready";
    }
}

void newGame() {
    menuOpen = false;
    player1.name = "Player 1";
    player1.isBot = false;
    player1.clearHand();

    player2.name = vsBotMode ? "AI Bot" : "Player 2";
    player2.isBot = vsBotMode;
    player2.clearHand();

    // Connect both players in a circular doubly linked list.
    player1.next = &player2;
    player1.prev = &player2;
    player2.next = &player1;
    player2.prev = &player1;

    current = &player1;

    while (!drawPile.empty()) drawPile.pop();
    while (!discardPile.empty()) discardPile.pop();

    // Create the 40-card deck: one card of each number (0-9) per color.
    vector<Card> deck;
    for (int c = 0; c < 4; c++) {
        for (int i = 0; i < 10; i++) {
            deck.push_back({c, i});
        }
    }

    shuffleDeck(deck);
    for (Card card : deck) {
        drawPile.push(card);
    }

    // Deal seven cards to each player.
    for (int i = 0; i < 7; i++) {
        drawCard(&player1);
        drawCard(&player2);
    }

    discardPile.push(drawPile.top());
    drawPile.pop();

    gameGraph.reset();
    syncGameFlags();
    botPending = false;
    message = "Player 1: Click Ready";
}

// Validate a selected card, update the piles and hand, then check for a win.
void playCard(int index) {
    if (current == nullptr || hidden || gameOver || discardPile.empty() ||
        index < 0 || index >= (int)current->hand.size()) return;

    Card card = current->hand[index];

    // Preserve the rule allowing any card after drawing if no match exists.
    if (matchesCard(card, discardPile.top()) || (drewCard && !hasMatch())) {
        discardPile.push(card);
        current->removeCard(index);

        if (current->hand.empty()) {
            changeState(GameState::Won);
            botPending = false;
            message = current->name + " WINS!";
        } else {
            nextTurn();
        }
    } else {
        message = "Card does not match!";
    }
}

// Tree: internal nodes ask questions; leaves contain the bot's actions.
enum class BotQuestion { HasMatch, AlreadyDrew, Leaf };
enum class BotAction { None, PlayMatch, Draw, PlayAny };

struct BotDecisionNode {
    BotQuestion question;
    BotAction action;
    const BotDecisionNode* yes;
    const BotDecisionNode* no;
};

const BotDecisionNode playMatchLeaf = {
    BotQuestion::Leaf, BotAction::PlayMatch, nullptr, nullptr
};
const BotDecisionNode drawLeaf = {
    BotQuestion::Leaf, BotAction::Draw, nullptr, nullptr
};
const BotDecisionNode playAnyLeaf = {
    BotQuestion::Leaf, BotAction::PlayAny, nullptr, nullptr
};
const BotDecisionNode alreadyDrewNode = {
    BotQuestion::AlreadyDrew, BotAction::None, &playAnyLeaf, &drawLeaf
};
const BotDecisionNode botTreeRoot = {
    BotQuestion::HasMatch, BotAction::None, &playMatchLeaf, &alreadyDrewNode
};

// Traverse the binary decision tree until reaching an action leaf.
BotAction decideBotAction() {
    const BotDecisionNode* node = &botTreeRoot;
    while (node->question != BotQuestion::Leaf) {
        bool answer = node->question == BotQuestion::HasMatch
                          ? hasMatch(current) : drewCard;
        node = answer ? node->yes : node->no;
    }
    return node->action;
}

// Let the decision tree choose the bot's next action.
void executeBotTurn() {
    botPending = false;
    if (menuOpen || gameOver || !current || !current->isBot ||
        (gameGraph.currentState() != GameState::BotTurn &&
         gameGraph.currentState() != GameState::BotAfterDraw)) return;

    BotAction action = decideBotAction();

    if (action == BotAction::Draw) {
        drawCard(current);
        changeState(GameState::BotAfterDraw);
        action = decideBotAction();
    }

    if (action == BotAction::PlayMatch) {
        const Card top = discardPile.top();
        for (int i = 0; i < (int)current->hand.size(); i++) {
            if (matchesCard(current->hand[i], top)) {
                playCard(i);
                return;
            }
        }
    } else if (action == BotAction::PlayAny) {
        if (!current->hand.empty()) {
            playCard(0);
        } else {
            nextTurn();
        }
    }
}

// Shared board layout: opponent at the top, piles in the center, active hand at the bottom.
struct UiRect {
    int x, y, w, h;

    bool contains(int mx, int my) const {
        return clicked(mx, my, x, y, w, h);
    }
};

struct HandLayout {
    int startX, startY, cardW, cardH, step;

    UiRect cardAt(int index) const {
        return {startX + index * step, startY, cardW, cardH};
    }
};

struct BoardLayout {
    UiRect menuButton, restartButton, botButton, personButton, menuTitle;
    UiRect drawCard, discardCard, drawLabel, discardLabel;
    UiRect opponentLabel, playerLabel, statusLabel, readyButton;
    int topY, bottomY, cardW, cardH;
};

// Compute drawing and mouse hitboxes from one layout for both operating systems.
BoardLayout getBoardLayout(int winW, int winH) {
    BoardLayout L;
    L.menuButton = {winW - 116, 12, 96, 34};
    L.restartButton = {winW - 270, 12, 144, 34};

    int buttonW = min(240, max(80, winW - 48));
    int menuY = max(20, winH / 2 - 64);
    L.menuTitle = {0, menuY - 60, winW, 38};
    L.botButton = {(winW - buttonW) / 2, menuY, buttonW, 48};
    L.personButton = {(winW - buttonW) / 2, menuY + 62, buttonW, 48};

    // The cards retain their solid colors, simple borders, and dark card backs.
    L.cardH = max(32, min(110, winH / 6));
    L.cardW = max(22, L.cardH * 7 / 10);
    L.topY = 56;
    L.bottomY = winH - L.cardH - 18;
    L.opponentLabel = {0, L.topY + L.cardH + 4, winW, 22};
    L.playerLabel = {0, L.bottomY - 25, winW, 22};

    int middleStart = L.opponentLabel.y + L.opponentLabel.h;
    int middleEnd = L.playerLabel.y - 4;
    int middleHeight = middleEnd - middleStart;
    int pileH = min(140, max(24, middleHeight - 92));
    int pileW = min(max(18, pileH * 7 / 10), max(18, (winW - 40) / 2));
    int pileGap = 16;
    int pileX = (winW - pileW * 2 - pileGap) / 2;
    int pileY = middleStart + max(0, (middleHeight - pileH - 92) / 2);
    L.drawCard = {pileX, pileY, pileW, pileH};
    L.discardCard = {pileX + pileW + pileGap, pileY, pileW, pileH};
    L.drawLabel = {pileX - 6, pileY + pileH + 3, pileW + 12, 22};
    L.discardLabel = {L.discardCard.x - 6, pileY + pileH + 3, pileW + 12, 22};
    L.statusLabel = {0, pileY + pileH + 26, winW, 22};
    L.readyButton = {(winW - 128) / 2, pileY + pileH + 52, 128, 32};
    return L;
}

// Center each hand. Large hands overlap slightly rather than leaving the window.
HandLayout getHandLayout(int winW, int y, int cardW, int cardH, int count) {
    int step = cardW + 8;
    if (count > 1) {
        step = max(1, min(step, (winW - 40 - cardW) / (count - 1)));
    }
    int totalW = count > 0 ? cardW + (count - 1) * step : 0;
    return {(winW - totalW) / 2, y, cardW, cardH, step};
}

// In two-person mode the current player sits at the bottom.
const Player* bottomPlayer() {
    return vsBotMode ? &player1 : current;
}

const Player* topPlayer() {
    return vsBotMode || current == &player1 ? &player2 : &player1;
}

// Never show the opponent's private cards; hide the active hand during handoffs.
const Player* faceUpPlayer() {
    if (menuOpen || gameOver || hidden) return nullptr;
    return bottomPlayer();
}

RGBColor numberInk(Card card) {
    return card.color == 3 ? RGBColor{30, 30, 30} : RGBColor{255, 255, 255};
}

void handleMouseClick(int mx, int my, int winW, int winH) {
    BoardLayout L = getBoardLayout(winW, winH);

    // A startup menu selects the game mode before dealing any cards.
    if (menuOpen) {
        if (L.botButton.contains(mx, my)) {
            vsBotMode = true;
            newGame();
        } else if (L.personButton.contains(mx, my)) {
            vsBotMode = false;
            newGame();
        }
        return;
    }

    if (L.menuButton.contains(mx, my)) {
        menuOpen = true;
        botPending = false; // Stop a scheduled bot turn while the menu is open.
        return;
    }
    if (L.restartButton.contains(mx, my)) {
        newGame();
        return;
    }

    if (gameOver || !current || current->isBot) return;

    // Wait for the next person to confirm that they are ready.
    if (hidden) {
        if (L.readyButton.contains(mx, my)) {
            changeState(GameState::HumanTurn);
            message = current->name + "'s turn";
        }
        return;
    }

    if (L.drawCard.contains(mx, my)) {
        if (hasMatch()) {
            message = "You have a matching card!";
        } else if (!drewCard) {
            bool drew = drawCard(current);
            changeState(GameState::HumanAfterDraw);

            if (!drew) {
                if (current->hand.empty()) {
                    nextTurn();
                } else {
                    message = "Deck empty! Play any card";
                }
            } else if (hasMatch()) {
                message = "Play a matching card";
            } else {
                message = "You may play any card";
            }
        }
        return;
    }

    // Check cards from right to left so an overlapping top card gets the click.
    HandLayout H = getHandLayout(winW, L.bottomY, L.cardW, L.cardH,
                                 (int)current->hand.size());
    for (int i = (int)current->hand.size() - 1; i >= 0; i--) {
        if (H.cardAt(i).contains(mx, my)) {
            playCard(i);
            break;
        }
    }
}

// Draw the same scene on Windows and Mac using their native drawing functions.
template <typename Renderer>
void drawScene(Renderer& r, int winW, int winH) {
    BoardLayout L = getBoardLayout(winW, winH);
    const RGBColor gray = {60, 60, 60};
    const RGBColor blue = {45, 75, 110};

    if (menuOpen) {
        r.text(L.menuTitle, "One", true);
        r.rect(L.botButton, gray);
        r.text(L.botButton, "Play vs Bot");
        r.rect(L.personButton, gray);
        r.text(L.personButton, "Play vs Person");
        return;
    }

    r.text({20, 12, max(1, winW - 300), 34}, "One", true);
    r.rect(L.restartButton, gray);
    r.text(L.restartButton, "Restart");
    r.rect(L.menuButton, blue);
    r.text(L.menuButton, "Menu");

    const Player* opponent = topPlayer();
    const Player* player = bottomPlayer();
    int opponentCount = (int)opponent->hand.size();
    int playerCount = (int)player->hand.size();

    // The opponent's cards are always face down.
    HandLayout top = getHandLayout(winW, L.topY, L.cardW, L.cardH, opponentCount);
    for (int i = 0; i < opponentCount; i++) {
        r.back(top.cardAt(i));
    }
    r.text(L.opponentLabel, opponent->name + " Cards: " + to_string(opponentCount));

    // Draw and discard stacks sit side by side in the middle.
    r.back(L.drawCard);
    r.text(L.drawCard, "Draw");
    if (!discardPile.empty()) r.card(L.discardCard, discardPile.top(), false);
    r.text(L.drawLabel, "Draw: " + to_string(drawPile.size()));
    r.text(L.discardLabel, "Discard");
    r.text(L.statusLabel, message);

    // The active hand is visible only when the player has clicked Ready.
    r.text(L.playerLabel, player->name + " Cards: " + to_string(playerCount));
    HandLayout bottom = getHandLayout(winW, L.bottomY, L.cardW, L.cardH, playerCount);
    const Player* visible = faceUpPlayer();
    for (int i = 0; i < playerCount; i++) {
        if (visible == player) {
            r.card(bottom.cardAt(i), player->hand[i], bottom.step < bottom.cardW);
        } else {
            r.back(bottom.cardAt(i));
        }
    }

    if (!gameOver && hidden) {
        r.rect(L.readyButton, gray);
        r.text(L.readyButton, "Ready");
    }
}

// ==========================================
// 2. PLATFORM-NATIVE RENDERING & WINDOWING
// ==========================================

#ifdef _WIN32

void winDrawText(HDC hdc, int x, int y, const string& str) {
    TextOutA(hdc, x, y, str.c_str(), (int)str.length());
}

void winDrawRect(HDC hdc, int x, int y, int w, int h, RGBColor c) {
    RECT rect = {x, y, x + w, y + h};
    HBRUSH brush = CreateSolidBrush(RGB(c.r, c.g, c.b));
    FillRect(hdc, &rect, brush);
    DeleteObject(brush);
    FrameRect(hdc, &rect, (HBRUSH)GetStockObject(WHITE_BRUSH));
}

void winDrawCard(HDC hdc, int x, int y, int w, int h, Card card) {
    winDrawRect(hdc, x, y, w, h, paletteColors[card.color]);
    string digit = to_string(card.number);
    HFONT font = CreateFontA(-max(12, min(w, h) * 2 / 3), 0, 0, 0, FW_BOLD,
                            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, "Arial");
    HGDIOBJ oldFont = SelectObject(hdc, font);
    RGBColor ink = numberInk(card);
    COLORREF oldColor = SetTextColor(hdc, RGB(ink.r, ink.g, ink.b));
    RECT area = {x, y, x + w, y + h};
    DrawTextA(hdc, digit.c_str(), (int)digit.size(), &area,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SetTextColor(hdc, oldColor);
    SelectObject(hdc, oldFont);
    DeleteObject(font);
}

// Draw the same neutral back regardless of the hidden card's value.
void winDrawBack(HDC hdc, int x, int y, int w, int h) {
    winDrawRect(hdc, x, y, w, h, {23, 38, 61});
    winDrawRect(hdc, x + 5, y + 5, w - 10, h - 10, {62, 92, 129});
}

// Windows adapter for the shared board renderer.
struct WinRenderer {
    HDC hdc;

    void rect(UiRect b, RGBColor c) {
        winDrawRect(hdc, b.x, b.y, b.w, b.h, c);
    }

    void text(UiRect b, const string& str, bool large = false) {
        RECT bounds = {b.x, b.y, b.x + b.w, b.y + b.h};
        HFONT font = nullptr;
        HGDIOBJ previous = nullptr;
        if (large) {
            font = CreateFontA(-26, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               DEFAULT_QUALITY, DEFAULT_PITCH, "Arial");
            if (font) previous = SelectObject(hdc, font);
        }
        DrawTextA(hdc, str.c_str(), (int)str.size(), &bounds,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (font) {
            SelectObject(hdc, previous);
            DeleteObject(font);
        }
    }

    void back(UiRect b) {
        winDrawBack(hdc, b.x, b.y, b.w, b.h);
    }

    void card(UiRect b, Card c, bool overlapping) {
        winDrawCard(hdc, b.x, b.y, b.w, b.h, c);
        // A small corner digit stays readable when the card overlaps another.
        if (overlapping) {
            RGBColor ink = numberInk(c);
            COLORREF prev = SetTextColor(hdc, RGB(ink.r, ink.g, ink.b));
            winDrawText(hdc, b.x + 3, b.y + 3, to_string(c.number));
            SetTextColor(hdc, prev);
        }
    }
};

// Process window events, mouse clicks, and the delayed bot turn.
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_GETMINMAXINFO: {
            // Prevent shrinking the board until the three rows overlap.
            MINMAXINFO* limits = reinterpret_cast<MINMAXINFO*>(lp);
            limits->ptMinTrackSize.x = 600;
            limits->ptMinTrackSize.y = 520;
            return 0;
        }
        case WM_TIMER: {
            if (botPending && chrono::steady_clock::now() >= botExecuteTime) {
                executeBotTurn();
                InvalidateRect(hwnd, NULL, TRUE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            RECT area;
            GetClientRect(hwnd, &area);
            handleMouseClick(LOWORD(lp), HIWORD(lp), area.right - area.left, area.bottom - area.top);
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);

            RECT area;
            GetClientRect(hwnd, &area);
            int winW = area.right - area.left;
            int winH = area.bottom - area.top;

            HBRUSH bg = CreateSolidBrush(RGB(20, 90, 50));
            FillRect(hdc, &area, bg);
            DeleteObject(bg);

            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(255, 255, 255));

            WinRenderer renderer = {hdc};
            drawScene(renderer, winW, winH);

            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

int main() {
    SetProcessDPIAware(); // The first screen is the mode menu.

    HINSTANCE instance = GetModuleHandle(NULL);
    WNDCLASSA wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = "OneGameWin";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.style = CS_HREDRAW | CS_VREDRAW;

    RegisterClassA(&wc);

    HWND hwnd = CreateWindowExA(
        0, "OneGameWin", "One",
        WS_OVERLAPPEDWINDOW,
        100, 100, 880, 680,
        NULL, NULL, instance, NULL
    );

    if (!hwnd) return 1;
    ShowWindow(hwnd, SW_SHOW);
    SetTimer(hwnd, 1, 50, NULL);

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}

#elif defined(__APPLE__)

// Bitmap glyphs provide readable text using only native Mac drawing APIs.
struct Glyph { char ch; uint8_t rows[7]; };
static const Glyph MAC_FONT[] = {
    {' ', {0,0,0,0,0,0,0}}, {'!', {4,4,4,4,4,0,4}}, {'-', {0,0,0,31,0,0,0}},
    {'/', {1,2,2,4,8,8,16}}, {':', {0,4,4,0,4,4,0}}, {'\'', {4,4,8,0,0,0,0}},
    {'(', {2,4,8,8,8,4,2}}, {')', {8,4,2,2,2,4,8}},
    {'0', {14,17,19,21,25,17,14}}, {'1', {4,12,4,4,4,4,14}},
    {'2', {14,17,1,2,4,8,31}}, {'3', {31,2,4,2,1,17,14}},
    {'4', {2,6,10,18,31,2,2}}, {'5', {31,16,30,1,1,17,14}},
    {'6', {6,8,16,30,17,17,14}}, {'7', {31,1,2,4,8,8,8}},
    {'8', {14,17,17,14,17,17,14}}, {'9', {14,17,17,15,1,2,12}},
    {'A', {14,17,17,31,17,17,17}}, {'B', {30,17,17,30,17,17,30}},
    {'C', {14,17,16,16,16,17,14}}, {'D', {28,18,17,17,17,18,28}},
    {'E', {31,16,16,30,16,16,31}}, {'F', {31,16,16,30,16,16,16}},
    {'G', {14,17,16,23,17,17,15}}, {'H', {17,17,17,31,17,17,17}},
    {'I', {14,4,4,4,4,4,14}}, {'J', {7,2,2,2,2,18,12}},
    {'K', {17,18,20,24,20,18,17}}, {'L', {16,16,16,16,16,16,31}},
    {'M', {17,27,21,21,17,17,17}}, {'N', {17,17,25,21,19,17,17}},
    {'O', {14,17,17,17,17,17,14}}, {'P', {30,17,17,30,16,16,16}},
    {'Q', {14,17,17,17,21,18,13}}, {'R', {30,17,17,30,20,18,17}},
    {'S', {15,16,16,14,1,1,30}}, {'T', {31,4,4,4,4,4,4}},
    {'U', {17,17,17,17,17,17,14}}, {'V', {17,17,17,17,17,10,4}},
    {'W', {17,17,17,21,21,27,17}}, {'X', {17,17,10,4,10,17,17}},
    {'Y', {17,17,10,4,4,4,4}}, {'Z', {31,1,2,4,8,16,31}}
};

template <typename Ret, typename... Args>
Ret msgSend(id obj, const char* selName, Args... args) {
    auto fn = reinterpret_cast<Ret (*)(id, SEL, Args...)>(objc_msgSend);
    return fn(obj, sel_registerName(selName), args...);
}

#if defined(__x86_64__)
template <typename Ret, typename... Args>
Ret msgSendStret(id obj, const char* selName, Args... args) {
    auto fn = reinterpret_cast<Ret (*)(id, SEL, Args...)>(objc_msgSend_stret);
    return fn(obj, sel_registerName(selName), args...);
}
#else
template <typename Ret, typename... Args>
Ret msgSendStret(id obj, const char* selName, Args... args) {
    return msgSend<Ret>(obj, selName, args...);
}
#endif

id cls(const char* name) {
    return (id)objc_getClass(name);
}

void cgDrawText(CGContextRef ctx, int x, int y, int winH, const string& str,
                int scale = 2, RGBColor ink = RGBColor{255, 255, 255}) {
    CGContextSetRGBFillColor(ctx, ink.r / 255.0, ink.g / 255.0, ink.b / 255.0, 1.0);
    int cursorX = x;
    for (char raw : str) {
        char c = (char)toupper((unsigned char)raw);
        const uint8_t* bitmap = nullptr;
        for (const auto& g : MAC_FONT) {
            if (g.ch == c) { bitmap = g.rows; break; }
        }
        if (bitmap) {
            for (int r = 0; r < 7; r++) {
                for (int col = 0; col < 5; col++) {
                    if (bitmap[r] & (1 << (4 - col))) {
                        CGFloat px = cursorX + col * scale;
                        CGFloat py = winH - (y + (r + 1) * scale);
                        CGContextFillRect(ctx, CGRectMake(px, py, scale, scale));
                    }
                }
            }
        }
        cursorX += 6 * scale;
    }
}

void cgDrawRect(CGContextRef ctx, int x, int y, int w, int h, int winH, RGBColor c) {
    CGRect rect = CGRectMake(x, winH - (y + h), w, h);
    CGContextSetRGBFillColor(ctx, c.r / 255.0, c.g / 255.0, c.b / 255.0, 1.0);
    CGContextFillRect(ctx, rect);
    CGContextSetRGBStrokeColor(ctx, 1.0, 1.0, 1.0, 1.0);
    CGContextSetLineWidth(ctx, 1.5);
    CGContextStrokeRect(ctx, rect);
}

void cgDrawCard(CGContextRef ctx, int x, int y, int w, int h, int winH, Card card) {
    cgDrawRect(ctx, x, y, w, h, winH, paletteColors[card.color]);
    int scale = max(1, min(w, h) / 10);
    cgDrawText(ctx, x + (w - 5 * scale) / 2, y + (h - 7 * scale) / 2,
               winH, to_string(card.number), scale, numberInk(card));
}

void cgDrawBack(CGContextRef ctx, int x, int y, int w, int h, int winH) {
    cgDrawRect(ctx, x, y, w, h, winH, {23, 38, 61});
    cgDrawRect(ctx, x + 5, y + 5, w - 10, h - 10, winH, {62, 92, 129});
}

// Mac adapter for the shared board renderer.
struct MacRenderer {
    CGContextRef ctx;
    int winH;

    void rect(UiRect b, RGBColor c) {
        cgDrawRect(ctx, b.x, b.y, b.w, b.h, winH, c);
    }

    void text(UiRect b, const string& str, bool large = false) {
        int scale = large ? 3 : 2;
        if ((int)str.size() * 6 * scale > b.w) scale = 1;
        int textW = (int)str.size() * 6 * scale - scale;
        cgDrawText(ctx, b.x + (b.w - textW) / 2,
                   b.y + (b.h - 7 * scale) / 2, winH, str, scale);
    }

    void back(UiRect b) {
        cgDrawBack(ctx, b.x, b.y, b.w, b.h, winH);
    }

    void card(UiRect b, Card c, bool overlapping) {
        cgDrawCard(ctx, b.x, b.y, b.w, b.h, winH, c);
        if (overlapping) {
            cgDrawText(ctx, b.x + 3, b.y + 3, winH,
                       to_string(c.number), 2, numberInk(c));
        }
    }
};

void onDrawRect(id self, SEL _cmd, CGRect dirtyRect) {
    CGRect bounds = msgSendStret<CGRect>(self, "bounds");
    int winW = (int)bounds.size.width;
    int winH = (int)bounds.size.height;

    id nsCtx = msgSend<id>(cls("NSGraphicsContext"), "currentContext");
    CGContextRef ctx = msgSend<CGContextRef>(nsCtx, "CGContext");

    CGContextSetRGBFillColor(ctx, 20.0 / 255.0, 90.0 / 255.0, 50.0 / 255.0, 1.0);
    CGContextFillRect(ctx, bounds);

    MacRenderer renderer = {ctx, winH};
    drawScene(renderer, winW, winH);
}

void onMouseDown(id self, SEL _cmd, id event) {
    CGPoint loc = msgSendStret<CGPoint>(event, "locationInWindow");
    CGPoint pt = msgSendStret<CGPoint>(self, "convertPoint:fromView:", loc, (id)nil);
    CGRect bounds = msgSendStret<CGRect>(self, "bounds");

    int winW = (int)bounds.size.width;
    int winH = (int)bounds.size.height;
    int mx = (int)pt.x;
    int my = winH - (int)pt.y;

    handleMouseClick(mx, my, winW, winH);
    msgSend<void>(self, "setNeedsDisplay:", (BOOL)1);
}

id globalGameView = nil;

void cfTimerCallback(CFRunLoopTimerRef timer, void* info) {
    if (botPending && chrono::steady_clock::now() >= botExecuteTime) {
        executeBotTurn();
        if (globalGameView != nil) {
            msgSend<void>(globalGameView, "setNeedsDisplay:", (BOOL)1);
        }
    }
}

BOOL onAppShouldTerminateAfterLastWindowClosed(id self, SEL _cmd, id app) {
    return 1;
}

int main() {
    // Initialize the Mac window and open the mode-selection screen.
    id pool = msgSend<id>(msgSend<id>(cls("NSAutoreleasePool"), "alloc"), "init");
    id app = msgSend<id>(cls("NSApplication"), "sharedApplication");
    msgSend<void>(app, "setActivationPolicy:", (long)0);

    Class appDelClass = objc_allocateClassPair((Class)cls("NSObject"), "UnoAppDelegate", 0);
    class_addMethod(appDelClass, sel_registerName("applicationShouldTerminateAfterLastWindowClosed:"),
                    (IMP)onAppShouldTerminateAfterLastWindowClosed, "B@:@");
    objc_registerClassPair(appDelClass);
    id appDel = msgSend<id>(msgSend<id>((id)appDelClass, "alloc"), "init");
    msgSend<void>(app, "setDelegate:", appDel);

    Class viewClass = objc_allocateClassPair((Class)cls("NSView"), "UnoGameView", 0);
    class_addMethod(viewClass, sel_registerName("drawRect:"), (IMP)onDrawRect, "v@:{CGRect={CGPoint=dd}{CGSize=dd}}");
    class_addMethod(viewClass, sel_registerName("mouseDown:"), (IMP)onMouseDown, "v@:@");
    objc_registerClassPair(viewClass);

    CGRect frame = CGRectMake(150, 150, 880, 680);
    unsigned long styleMask = (1 << 0) | (1 << 1) | (1 << 2) | (1 << 3);

    id window = msgSend<id>(cls("NSWindow"), "alloc");
    window = msgSend<id>(window, "initWithContentRect:styleMask:backing:defer:", frame, styleMask, (unsigned long)2, (BOOL)0);

    id titleStr = msgSend<id>(cls("NSString"), "stringWithUTF8String:", "One");
    msgSend<void>(window, "setTitle:", titleStr);
    msgSend<void>(window, "setContentMinSize:", CGSizeMake(580, 480));

    globalGameView = msgSend<id>(msgSend<id>((id)viewClass, "alloc"), "initWithFrame:", frame);
    msgSend<void>(window, "setContentView:", globalGameView);
    msgSend<void>(window, "makeKeyAndOrderFront:", (id)nil);

    CFRunLoopTimerContext timerCtx = {0, nullptr, nullptr, nullptr, nullptr};
    CFRunLoopTimerRef timer = CFRunLoopTimerCreate(
        kCFAllocatorDefault, CFAbsoluteTimeGetCurrent() + 0.05, 0.05, 0, 0, cfTimerCallback, &timerCtx
    );
    CFRunLoopAddTimer(CFRunLoopGetMain(), timer, kCFRunLoopCommonModes);

    msgSend<void>(app, "activateIgnoringOtherApps:", (BOOL)1);
    msgSend<void>(app, "run");

    msgSend<void>(pool, "drain");
    return 0;
}

#endif
