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

struct Card {
    int color; // 0: Red, 1: Blue, 2: Green, 3: Yellow
    int number; // 0 through 9
};

bool matchesCard(const Card& a, const Card& b) {
    return a.color == b.color || a.number == b.number;
}

struct Player {
    string name;
    vector<Card> hand;
    unordered_map<int, int> colorCounts;
    unordered_map<int, int> numberCounts;
    bool isBot = false;
    Player* next = nullptr;
    Player* prev = nullptr;

    void addCard(Card card) {
        hand.push_back(card);
        colorCounts[card.color]++;
        numberCounts[card.number]++;
    }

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

stack<Card> drawPile;
stack<Card> discardPile;

mt19937 rng(random_device{}());

bool gameOver = false;
bool hidden = true;
bool drewCard = false;
bool vsBotMode = false;
bool botPending = false;
chrono::steady_clock::time_point botExecuteTime;

string message;

// Graph: each vertex is a game state; each directed edge is a legal transition.
enum class GameState {
    Ready, HumanTurn, HumanAfterDraw, BotTurn, BotAfterDraw, Won, Count
};

class GameStateGraph {
    vector<vector<GameState>> adjacency;
    GameState state = GameState::Ready;

    static size_t index(GameState s) {
        return static_cast<size_t>(s);
    }

    void addEdge(GameState from, GameState to) {
        adjacency[index(from)].push_back(to);
    }

public:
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

void shuffleDeck(vector<Card>& deck) {
    shuffle(deck.begin(), deck.end(), rng);
}

bool drawCard(Player* player) {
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

bool hasMatch(Player* p = current) {
    if (discardPile.empty()) return true;
    const Card& top = discardPile.top();
    return p != nullptr &&
           (p->hasColor(top.color) || p->hasNumber(top.number));
}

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
    player1.name = "Player 1";
    player1.isBot = false;
    player1.clearHand();

    player2.name = vsBotMode ? "AI Bot" : "Player 2";
    player2.isBot = vsBotMode;
    player2.clearHand();

    player1.next = &player2;
    player1.prev = &player2;
    player2.next = &player1;
    player2.prev = &player1;

    current = &player1;

    while (!drawPile.empty()) drawPile.pop();
    while (!discardPile.empty()) discardPile.pop();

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

    for (int i = 0; i < 3; i++) {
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

void playCard(int index) {
    if (current == nullptr || hidden || gameOver || discardPile.empty() ||
        index < 0 || index >= (int)current->hand.size()) return;

    Card card = current->hand[index];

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

BotAction decideBotAction() {
    const BotDecisionNode* node = &botTreeRoot;
    while (node->question != BotQuestion::Leaf) {
        bool answer = node->question == BotQuestion::HasMatch
                          ? hasMatch(current) : drewCard;
        node = answer ? node->yes : node->no;
    }
    return node->action;
}

void executeBotTurn() {
    botPending = false;
    if (gameOver || !current || !current->isBot ||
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

// Reserve extra board space only in player-vs-bot mode.
int boardOffset() {
    return vsBotMode ? 55 : 0;
}

struct BotHandLayout {
    int startX, startY, cardW, cardH, step;
};

BotHandLayout getBotHandLayout(int winW, int count) {
    BotHandLayout L = {35, 115, 32, 46, 40};
    if (count > 1) {
        L.step = max(1, min(L.step, (winW - 70 - L.cardW) / (count - 1)));
    }
    return L;
}

// In bot mode the user's hand remains visible while the bot is thinking.
// Never return the bot's private hand for face-up rendering.
const Player* faceUpPlayer() {
    if (gameOver || hidden) return nullptr;
    return vsBotMode ? &player1 : current;
}

RGBColor numberInk(Card card) {
    return card.color == 3 ? RGBColor{30, 30, 30} : RGBColor{255, 255, 255};
}

struct HandLayout {
    int cols, cardW, cardH, gapX, gapY, startX, startY;
};

HandLayout getHandLayout(int winW, int winH, int handSize) {
    HandLayout L;
    L.startX = 35;
    L.startY = 340 + boardOffset();
    int availW = max(200, winW - 70);
    int availH = max(120, winH - L.startY - 25);

    L.cols = 10;
    L.cardW = 65;
    L.cardH = 65;
    L.gapX = 11;
    L.gapY = 10;

    if (handSize > 0) {
        int rows = (handSize + L.cols - 1) / L.cols;
        while (rows * (L.cardH + L.gapY) > availH && L.cardW > 24) {
            L.cols += 2;
            L.cardW = max(24, (availW - (L.cols - 1) * 6) / L.cols);
            L.cardH = L.cardW;
            L.gapX = 6;
            L.gapY = 6;
            rows = (handSize + L.cols - 1) / L.cols;
        }
    }
    return L;
}

void handleMouseClick(int mx, int my, int winW, int winH) {
    int restartBtnW = 200, restartBtnH = 40;
    int restartBtnX = winW - restartBtnW - 25;
    int restartBtnY = 20;

    int modeBtnW = 200, modeBtnH = 40;
    int modeBtnX = winW - modeBtnW - 25;
    int modeBtnY = 70;

    if (clicked(mx, my, restartBtnX, restartBtnY, restartBtnW, restartBtnH)) {
        newGame();
        return;
    }

    if (clicked(mx, my, modeBtnX, modeBtnY, modeBtnW, modeBtnH)) {
        vsBotMode = !vsBotMode;
        newGame();
        return;
    }

    if (gameOver || current->isBot) return;

    if (hidden) {
        if (clicked(mx, my, 340, 300 + boardOffset(), 140, 50)) {
            changeState(GameState::HumanTurn);
            message = current->name + "'s turn";
        }
        return;
    }

    if (clicked(mx, my, 250, 130 + boardOffset(), 100, 130)) {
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

    HandLayout L = getHandLayout(winW, winH, (int)current->hand.size());
    for (int i = 0; i < (int)current->hand.size(); i++) {
        int x = L.startX + (i % L.cols) * (L.cardW + L.gapX);
        int y = L.startY + (i / L.cols) * (L.cardH + L.gapY);
        if (clicked(mx, my, x, y, L.cardW, L.cardH)) {
            playCard(i);
            break;
        }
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

void winDrawBack(HDC hdc, int x, int y, int w, int h) {
    winDrawRect(hdc, x, y, w, h, {23, 38, 61});
    winDrawRect(hdc, x + 5, y + 5, w - 10, h - 10, {62, 92, 129});
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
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

            winDrawText(hdc, 30, 30, vsBotMode ? "UNO - Player vs AI Bot" : "UNO - Two Players");
            winDrawText(hdc, 30, 65, player1.name + " Cards: " + to_string(player1.hand.size()));
            winDrawText(hdc, 30, 90, player2.name + " Cards: " + to_string(player2.hand.size()));

            int restartBtnW = 200, restartBtnH = 40;
            int restartBtnX = winW - restartBtnW - 25;
            winDrawRect(hdc, restartBtnX, 20, restartBtnW, restartBtnH, {60, 60, 60});
            winDrawText(hdc, restartBtnX + 35, 32, "Shuffle / Restart");

            int modeBtnW = 200, modeBtnH = 40;
            int modeBtnX = winW - modeBtnW - 25;
            winDrawRect(hdc, modeBtnX, 70, modeBtnW, modeBtnH, {45, 75, 110});
            winDrawText(hdc, modeBtnX + 42, 82, vsBotMode ? "Mode: vs AI Bot" : "Mode: 2 Players");

            if (vsBotMode) {
                int count = (int)player2.hand.size();
                BotHandLayout B = getBotHandLayout(winW, count);
                for (int i = 0; i < count; i++) {
                    winDrawBack(hdc, B.startX + i * B.step, B.startY, B.cardW, B.cardH);
                }
            }

            int offset = boardOffset();
            winDrawBack(hdc, 250, 130 + offset, 100, 130);
            winDrawText(hdc, 282, 185 + offset, "DRAW");
            winDrawText(hdc, 260, 270 + offset, "Draw: " + to_string(drawPile.size()));

            if (!discardPile.empty()) {
                winDrawCard(hdc, 450, 130 + offset, 100, 130, discardPile.top());
            }
            winDrawText(hdc, 458, 270 + offset, "Discard Pile");
            winDrawText(hdc, 30, 305 + offset, message);

            if (!gameOver && hidden) {
                winDrawRect(hdc, 340, 300 + offset, 140, 50, {60, 60, 60});
                winDrawText(hdc, 388, 317 + offset, "Ready");
            }

            const Player* visible = faceUpPlayer();
            if (visible) {
                HandLayout L = getHandLayout(winW, winH, (int)visible->hand.size());
                for (int i = 0; i < (int)visible->hand.size(); i++) {
                    int x = L.startX + (i % L.cols) * (L.cardW + L.gapX);
                    int y = L.startY + (i / L.cols) * (L.cardH + L.gapY);
                    winDrawCard(hdc, x, y, L.cardW, L.cardH, visible->hand[i]);
                }
            }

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
    SetProcessDPIAware();
    newGame();

    HINSTANCE instance = GetModuleHandle(NULL);
    WNDCLASSA wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = "UNOGameWin";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.style = CS_HREDRAW | CS_VREDRAW;

    RegisterClassA(&wc);

    HWND hwnd = CreateWindowExA(
        0, "UNOGameWin", "UNO - Cross-Platform (Windows & Mac)",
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

void onDrawRect(id self, SEL _cmd, CGRect dirtyRect) {
    CGRect bounds = msgSendStret<CGRect>(self, "bounds");
    int winW = (int)bounds.size.width;
    int winH = (int)bounds.size.height;

    id nsCtx = msgSend<id>(cls("NSGraphicsContext"), "currentContext");
    CGContextRef ctx = msgSend<CGContextRef>(nsCtx, "CGContext");

    CGContextSetRGBFillColor(ctx, 20.0 / 255.0, 90.0 / 255.0, 50.0 / 255.0, 1.0);
    CGContextFillRect(ctx, bounds);

    cgDrawText(ctx, 30, 25, winH, vsBotMode ? "UNO - PLAYER VS AI BOT" : "UNO - TWO PLAYERS", 2);
    cgDrawText(ctx, 30, 65, winH, player1.name + " Cards: " + to_string(player1.hand.size()), 2);
    cgDrawText(ctx, 30, 90, winH, player2.name + " Cards: " + to_string(player2.hand.size()), 2);

    int restartBtnW = 200, restartBtnH = 40;
    int restartBtnX = winW - restartBtnW - 25;
    cgDrawRect(ctx, restartBtnX, 20, restartBtnW, restartBtnH, winH, {60, 60, 60});
    cgDrawText(ctx, restartBtnX + 8, 33, winH, "SHUFFLE / RESTART", 2);

    int modeBtnW = 200, modeBtnH = 40;
    int modeBtnX = winW - modeBtnW - 25;
    cgDrawRect(ctx, modeBtnX, 70, modeBtnW, modeBtnH, winH, {45, 75, 110});
    cgDrawText(ctx, modeBtnX + 12, 83, winH, vsBotMode ? "MODE: VS AI BOT" : "MODE: 2 PLAYERS", 2);

    if (vsBotMode) {
        int count = (int)player2.hand.size();
        BotHandLayout B = getBotHandLayout(winW, count);
        for (int i = 0; i < count; i++) {
            cgDrawBack(ctx, B.startX + i * B.step, B.startY, B.cardW, B.cardH, winH);
        }
    }

    int offset = boardOffset();
    cgDrawBack(ctx, 250, 130 + offset, 100, 130, winH);
    cgDrawText(ctx, 276, 185 + offset, winH, "DRAW", 2);
    cgDrawText(ctx, 252, 270 + offset, winH, "DRAW: " + to_string(drawPile.size()), 2);

    if (!discardPile.empty()) {
        cgDrawCard(ctx, 450, 130 + offset, 100, 130, winH, discardPile.top());
    }
    cgDrawText(ctx, 445, 270 + offset, winH, "DISCARD PILE", 2);
    cgDrawText(ctx, 30, 305 + offset, winH, message, 2);

    if (!gameOver && hidden) {
        cgDrawRect(ctx, 340, 300 + offset, 140, 50, winH, {60, 60, 60});
        cgDrawText(ctx, 378, 318 + offset, winH, "READY", 2);
    }

    const Player* visible = faceUpPlayer();
    if (visible) {
        HandLayout L = getHandLayout(winW, winH, (int)visible->hand.size());
        for (int i = 0; i < (int)visible->hand.size(); i++) {
            int x = L.startX + (i % L.cols) * (L.cardW + L.gapX);
            int y = L.startY + (i / L.cols) * (L.cardH + L.gapY);
            cgDrawCard(ctx, x, y, L.cardW, L.cardH, winH, visible->hand[i]);
        }
    }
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
    newGame();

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

    id titleStr = msgSend<id>(cls("NSString"), "stringWithUTF8String:", "UNO - Cross-Platform (Mac & Windows)");
    msgSend<void>(window, "setTitle:", titleStr);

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
