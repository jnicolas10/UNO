#include <windows.h>
#include <iostream>
#include <vector>
#include <stack>
#include <algorithm>
#include <random>
#include <string>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

using namespace std;

// Card structure
struct Card {
    int color;
};

// Player node
struct Player {
    string name;
    vector<Card> hand;

    Player* next;
    Player* prev;
};

// Circular doubly linked list
Player player1;
Player player2;
Player* current;

// Stacks
stack<Card> drawPile;
stack<Card> discardPile;

mt19937 rng(random_device{}());

bool gameOver = false;
bool hidden = true;
bool drewCard = false;

string message;

COLORREF colors[] = {
    RGB(220, 40, 40),    // Red
    RGB(40, 90, 220),    // Blue
    RGB(40, 170, 70),    // Green
    RGB(240, 200, 30)    // Yellow
};

// Shuffle the deck
void shuffleDeck(vector<Card>& deck) {
    shuffle(deck.begin(), deck.end(), rng);
}

// Draw a card
void drawCard(Player* player) {
    // Recycle discard pile when necessary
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
        player->hand.push_back(drawPile.top());
        drawPile.pop();
    }
}

// Start a new game
void newGame() {
    player1.name = "Player 1";
    player2.name = "Player 2";

    player1.hand.clear();
    player2.hand.clear();

    // Connect players in both directions
    player1.next = &player2;
    player1.prev = &player2;

    player2.next = &player1;
    player2.prev = &player1;

    current = &player1;

    while (!drawPile.empty()) {
        drawPile.pop();
    }

    while (!discardPile.empty()) {
        discardPile.pop();
    }

    vector<Card> deck;

    // Create 40 cards, 10 of each color
    for (int c = 0; c < 4; c++) {
        for (int i = 0; i < 10; i++) {
            deck.push_back({ c });
        }
    }

    shuffleDeck(deck);

    for (Card card : deck) {
        drawPile.push(card);
    }

    // Deal three cards to each player
    for (int i = 0; i < 3; i++) {
        drawCard(&player1);
        drawCard(&player2);
    }

    discardPile.push(drawPile.top());
    drawPile.pop();

    gameOver = false;
    hidden = true;
    drewCard = false;

    message = "Player 1: Click Ready";
}

// Check if the player has a matching card
bool hasMatch() {
    for (Card card : current->hand) {
        if (card.color == discardPile.top().color) {
            return true;
        }
    }

    return false;
}

// Switch players
void nextTurn() {
    current = current->next;

    hidden = true;
    drewCard = false;

    message = current->name + ": Click Ready";
}

// Play a card
void playCard(int index) {
    Card card = current->hand[index];

    if (card.color == discardPile.top().color ||
        (drewCard && !hasMatch())) {

        discardPile.push(card);

        current->hand.erase(
            current->hand.begin() + index
        );

        if (current->hand.empty()) {
            gameOver = true;
            message = current->name + " WINS!";
        }
        else {
            nextTurn();
        }
    }
    else {
        message = "Card does not match!";
    }
}

// Draw text on the window
void text(HDC hdc, int x, int y, string str) {
    TextOutA(hdc, x, y, str.c_str(),
        (int)str.length());
}

// Draw a colored rectangle
void rectangle(HDC hdc, int x, int y,
    int w, int h, COLORREF color) {

    RECT rect = { x, y, x + w, y + h };

    HBRUSH brush = CreateSolidBrush(color);

    FillRect(hdc, &rect, brush);
    DeleteObject(brush);

    FrameRect(hdc, &rect,
        (HBRUSH)GetStockObject(WHITE_BRUSH));
}

// Check if a rectangle was clicked
bool clicked(int mx, int my, int x, int y,
    int w, int h) {

    return mx >= x && mx < x + w &&
        my >= y && my < y + h;
}

// Window function
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg,
    WPARAM wp, LPARAM lp) {

    switch (msg) {

    case WM_LBUTTONDOWN: {
        int mx = LOWORD(lp);
        int my = HIWORD(lp);

        // Restart button
        if (clicked(mx, my, 650, 20, 150, 40)) {
            newGame();
        }

        else if (!gameOver) {

            // Ready button
            if (hidden) {
                if (clicked(mx, my, 340, 300, 120, 50)) {
                    hidden = false;
                    message = current->name + "'s turn";
                }
            }

            // Draw pile
            else if (clicked(mx, my, 250, 130, 100, 130)) {

                if (hasMatch()) {
                    message = "You have a matching card!";
                }
                else if (!drewCard) {
                    drawCard(current);
                    drewCard = true;

                    if (hasMatch()) {
                        message = "Play a matching card";
                    }
                    else {
                        message = "You may play any color";
                    }
                }
            }

            // Click a card in the player's hand
            else {
                for (int i = 0;
                    i < (int)current->hand.size(); i++) {

                    int x = 40 + (i % 10) * 76;
                    int y = 330 + (i / 10) * 75;

                    if (clicked(mx, my, x, y, 65, 65)) {
                        playCard(i);
                        break;
                    }
                }
            }
        }

        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT area;
        GetClientRect(hwnd, &area);

        HBRUSH background =
            CreateSolidBrush(RGB(20, 90, 50));

        FillRect(hdc, &area, background);
        DeleteObject(background);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(255, 255, 255));

        text(hdc, 30, 30, "UNO - Two Players");

        text(hdc, 30, 70,
            "Player 1 Cards: " +
            to_string(player1.hand.size()));

        text(hdc, 30, 90,
            "Player 2 Cards: " +
            to_string(player2.hand.size()));

        // Restart button
        rectangle(hdc, 650, 20, 150, 40,
            RGB(60, 60, 60));

        text(hdc, 670, 32, "Shuffle / Restart");

        // Draw pile
        rectangle(hdc, 250, 130, 100, 130,
            RGB(20, 20, 20));

        text(hdc, 280, 180, "UNO");

        text(hdc, 260, 270,
            "Draw: " + to_string(drawPile.size()));

        // Discard pile
        rectangle(hdc, 450, 130, 100, 130,
            colors[discardPile.top().color]);

        text(hdc, 460, 270, "Discard Pile");

        // Display message
        text(hdc, 30, 295, message);

        if (!gameOver) {

            // Hide hand between turns
            if (hidden) {
                rectangle(hdc, 340, 300, 120, 50,
                    RGB(60, 60, 60));

                text(hdc, 375, 317, "Ready");
            }
            else {
                // Display current player's hand
                for (int i = 0;
                    i < (int)current->hand.size(); i++) {

                    int x = 40 + (i % 10) * 76;
                    int y = 330 + (i / 10) * 75;

                    rectangle(
                        hdc, x, y, 65, 65,
                        colors[current->hand[i].color]
                    );
                }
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
    newGame();

    HINSTANCE instance = GetModuleHandle(NULL);

    WNDCLASSA wc = {};

    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = "UNOGame";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);

    RegisterClassA(&wc);

    HWND hwnd = CreateWindowExA(
        0,
        "UNOGame",
        "UNO - 1v1",
        WS_OVERLAPPED | WS_CAPTION |
        WS_SYSMENU | WS_MINIMIZEBOX,
        100, 100,
        850, 680,
        NULL, NULL,
        instance, NULL
    );

    if (hwnd == NULL) {
        return 1;
    }

    ShowWindow(hwnd, SW_SHOW);

    MSG msg = {};

    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return 0;
}