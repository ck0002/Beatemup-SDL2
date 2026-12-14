#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <string.h>

// Blok extern "C" zapewnia kompatybilność linkowania biblioteki C (SDL2) z kompilatorem C++.
extern "C" {
#include "./SDL2-2.0.10/include/SDL.h"
#include "./SDL2-2.0.10/include/SDL_main.h"
}

// =============================================================
// STAŁE KONFIGURACYJNE I PARAMETRY SILNIKA (CONSTANTS)
// =============================================================

// Ustawienia ekranu i renderowania
#define SCREEN_WIDTH            640
#define SCREEN_HEIGHT           480
#define CHARSET_TILE_SIZE       8       // Rozmiar znaku w atlasie czcionki (8x8 px)

// Fizyka i parametry świata
#define HORIZON_Y               320     // Linia zbiegu perspektywy (horyzont)
#define PLAYER_SPEED            250.0  // Prędkość poruszania się (piksele na sekundę)
#define DEFAULT_WORLD_WIDTH     2000.0  // Domyślna szerokość poziomu (fallback)
#define DEFAULT_HP              100     // Domyślne zdrowie gracza

// Wymiary i skalowanie obiektów
#define SPRITE_BASE_SIZE        64      // Bazowy rozmiar sprite'a postaci (px)
#define SPRITE_MIN_SIZE         10      // Minimalny rozmiar sprite'a przy skalowaniu
#define PERSPECTIVE_FACTOR      0.3     // Współczynnik skalowania głębi (Depth Scaling Factor)
#define COLLISION_MARGIN_BOTTOM 96      // Margines dolny ekranu dla kolizji
#define CAMERA_SCROLL_MARGIN    150     // Odległość od krawędzi ekranu aktywująca scrolling

// Animacje i Timery
#define ANIM_SPEED_WALK         10.0    // Prędkość animacji chodzenia (klatki/sek)
#define ANIM_SPEED_ATTACK       12.0    // Prędkość animacji ataku
#define ATTACK_1_DURATION       0.5     // Czas trwania ataku 1 (sekundy)
#define ATTACK_2_DURATION       0.7     // Czas trwania ataku 2 (sekundy)
#define ANIM_FRAMES_WALK        9       // Liczba klatek w wierszu (chodzenie)
#define ANIM_FRAMES_ATK1        12      // Liczba klatek w wierszu (atak ręką)
#define ANIM_FRAMES_ATK2        8       // Liczba klatek w wierszu (atak laską)

// Definicje Stanów Maszyny Stanów (Finite State Machine)
#define STATE_MENU              0
#define STATE_GAME              1
#define STATE_PAUSE             2

// Stany Animacji Postaci
#define CHAR_STATE_IDLE         0
#define CHAR_STATE_ATK1         1
#define CHAR_STATE_ATK2         2

// Kierunki (odpowiadają wierszom w spritesheet)
#define DIR_UP                  0
#define DIR_LEFT                1
#define DIR_DOWN                2
#define DIR_RIGHT               3

// =============================================================
// STRUKTURY DANYCH (DATA STRUCTURES)
// =============================================================

// Przechowuje mapowanie wejścia (Input Mapping).
// Pozwala na dynamiczną zmianę klawiszy bez rekompilacji.
struct GameControls {
    SDL_Scancode up;        // Scancode (fizyczna pozycja) dla ruchu ciągłego
    SDL_Scancode down;
    SDL_Scancode left;
    SDL_Scancode right;
    SDL_Keycode attack1;    // Keycode (wartość logiczna) dla akcji jednorazowych
    SDL_Keycode attack2;
};

// Reprezentuje encję gracza w świecie gry.
struct Player {
    double x, y;            // Pozycja w świecie (double dla precyzji przy Delta Time)
    int hp;                 // Punkty zdrowia
    int state;              // Aktualny stan animacji (IDLE, ATK1, ATK2)
    double actionTimer;     // Licznik czasu do zakończenia obecnej akcji (cooldown)
    int direction;          // Wektor kierunku patrzenia
    double animFrame;       // Akumulator klatki animacji (np. 4.5 -> klatka 4)
};

// Przechowuje globalny stan świata i kamery.
struct GameWorld {
    double cameraX;         // Przesunięcie viewportu (Oś X)
    double worldWidth;      // Całkowita długość poziomu
    int gameState;          // Aktualny stan aplikacji (MENU/GAME/PAUSE)
    double gameTime;        // Czas trwania rozgrywki (w sekundach)
};

// =============================================================
// FUNKCJE POMOCNICZE (UTILITY FUNCTIONS)
// =============================================================

// Renderuje ciąg znaków używając bitmapy czcionki (Bitmap Font Rendering).
// Mapuje kody ASCII na współrzędne w atlasie 'charset'.
void DrawString(SDL_Surface* screen, int x, int y, const char* text, SDL_Surface* charset) {
    int px, py, c;
    SDL_Rect s, d;
    s.w = CHARSET_TILE_SIZE; s.h = CHARSET_TILE_SIZE;
    d.w = CHARSET_TILE_SIZE; d.h = CHARSET_TILE_SIZE;

    while (*text) {
        c = *text & 255;
        // Obliczenie pozycji w siatce 16x16 atlasu
        px = (c % 16) * CHARSET_TILE_SIZE;
        py = (c / 16) * CHARSET_TILE_SIZE;
        s.x = px; s.y = py;
        d.x = x; d.y = y;

        SDL_BlitSurface(charset, &s, screen, &d);
        x += CHARSET_TILE_SIZE; text++;
    }
}

// Inicjalizuje lub resetuje parametry rozgrywki do stanu początkowego.
// Wywoływana przy starcie aplikacji oraz restarcie poziomu.
void ResetGame(Player* p, GameWorld* world, double loadedWidth, int loadedHP) {
    p->x = 100.0;
    p->y = HORIZON_Y + 50.0;
    p->hp = loadedHP;
    p->state = CHAR_STATE_IDLE;
    p->actionTimer = 0.0;
    p->direction = DIR_RIGHT;
    p->animFrame = 0.0;

    world->cameraX = 0.0;
    world->gameTime = 0.0;
    world->worldWidth = loadedWidth;
}

// =============================================================
// GŁÓWNA FUNKCJA PROGRAMU (MAIN ENTRY POINT)
// =============================================================
int main(int argc, char** argv) {
    // Zmienne pętli głównej i zarządzania czasem
    int t1, t2, quit = 0;
    double delta;       // Czas ramki (Frame Time)
    SDL_Event event;    // Bufor zdarzeń systemowych

    // Zasoby graficzne (Surface - pamięć RAM)
    SDL_Surface* screen, * charset;
    SDL_Surface* menuBG, * background, * stopBG;
    SDL_Surface* walkSprite, * attackHand, * attackCane;

    // Zasoby renderera (Texture - pamięć VRAM)
    SDL_Texture* scrtex;
    SDL_Renderer* renderer;
    SDL_Window* window;

    // Inicjalizacja biblioteki SDL
    if (SDL_Init(SDL_INIT_EVERYTHING) != 0) return 1;
    if (SDL_CreateWindowAndRenderer(SCREEN_WIDTH, SCREEN_HEIGHT, 0, &window, &renderer) != 0) return 1;

    // Utworzenie bufora programowego (Backbuffer)
    screen = SDL_CreateRGBSurface(0, SCREEN_WIDTH, SCREEN_HEIGHT, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
    scrtex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCREEN_WIDTH, SCREEN_HEIGHT);

    // --- ŁADOWANIE ASSETÓW ---
    charset = SDL_LoadBMP("./cs8x8.bmp");
    menuBG = SDL_LoadBMP("./menu.bmp");
    background = SDL_LoadBMP("./background2.bmp");
    stopBG = SDL_LoadBMP("./stop.bmp");

    walkSprite = SDL_LoadBMP("./player.bmp");
    attackHand = SDL_LoadBMP("./attack_hand.bmp");
    attackCane = SDL_LoadBMP("./attack_cane.bmp");

    // Weryfikacja poprawności wczytania plików
    if (!charset || !menuBG || !background || !stopBG || !walkSprite) {
        printf("CRITICAL ERROR: Missing graphics files (ensure .bmp files are in executable directory).\n");
        return 1;
    }

    // Konfiguracja Color Key (przezroczystość dla koloru białego - 0xFFFFFF)
    Uint32 white = SDL_MapRGB(walkSprite->format, 255, 255, 255);
    if (walkSprite) SDL_SetColorKey(walkSprite, SDL_TRUE, white);
    if (attackHand) SDL_SetColorKey(attackHand, SDL_TRUE, white);
    if (attackCane) SDL_SetColorKey(attackCane, SDL_TRUE, white);
    // Color Key dla czcionki (czarne tło)
    if (charset) SDL_SetColorKey(charset, SDL_TRUE, SDL_MapRGB(charset->format, 0, 0, 0));

    // --- PARSOWANIE KONFIGURACJI Z PLIKU ---
    double loadedWidth = DEFAULT_WORLD_WIDTH;
    int loadedHP = DEFAULT_HP;

    // Domyślne mapowanie klawiszy (fallback)
    GameControls ctrl = { SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDLK_x, SDLK_y };

    FILE* f = fopen("level.txt", "r");
    if (f) {
        char keyName[32]; // Bufor pomocniczy na odczyt nazw klawiszy

        // Odczyt parametrów świata
        fscanf(f, "%lf", &loadedWidth);
        fscanf(f, "%d", &loadedHP);

        // Odczyt i mapowanie klawiszy ruchu (String -> SDL_Scancode)
        if (fscanf(f, "%s", keyName) == 1) ctrl.up = SDL_GetScancodeFromName(keyName);
        if (fscanf(f, "%s", keyName) == 1) ctrl.down = SDL_GetScancodeFromName(keyName);
        if (fscanf(f, "%s", keyName) == 1) ctrl.left = SDL_GetScancodeFromName(keyName);
        if (fscanf(f, "%s", keyName) == 1) ctrl.right = SDL_GetScancodeFromName(keyName);

        // Odczyt i mapowanie klawiszy akcji (String -> SDL_Keycode)
        if (fscanf(f, "%s", keyName) == 1) ctrl.attack1 = SDL_GetKeyFromName(keyName);
        if (fscanf(f, "%s", keyName) == 1) ctrl.attack2 = SDL_GetKeyFromName(keyName);

        fclose(f);
    }

    // Inicjalizacja obiektów gry
    Player p;
    GameWorld world;
    world.gameState = STATE_MENU; // Punkt startowy aplikacji

    ResetGame(&p, &world, loadedWidth, loadedHP);

    t1 = SDL_GetTicks(); // Start zegara

    // =========================================================
    // GŁÓWNA PĘTLA GRY (GAME LOOP)
    // =========================================================
    while (!quit) {
        // Obliczanie Delta Time (dt)
        t2 = SDL_GetTicks();
        delta = (t2 - t1) * 0.001; // Konwersja na sekundy
        t1 = t2;

        // Aktualizacja licznika czasu gry (tylko podczas rozgrywki)
        if (world.gameState == STATE_GAME) world.gameTime += delta;

        // --- OBSŁUGA WEJŚCIA (EVENT POLLING) ---
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) quit = 1;

            if (event.type == SDL_KEYDOWN) {
                // Kontekst: MENU GŁÓWNE
                if (world.gameState == STATE_MENU) {
                    if (event.key.keysym.sym == SDLK_ESCAPE) quit = 1;
                    if (event.key.keysym.sym == SDLK_n) {
                        ResetGame(&p, &world, loadedWidth, loadedHP);
                        world.gameState = STATE_GAME; // Przejście do gry
                    }
                }
                // Kontekst: ROZGRYWKA (GAMEPLAY)
                else if (world.gameState == STATE_GAME) {
                    // ESC przełącza na PAUZĘ
                    if (event.key.keysym.sym == SDLK_ESCAPE) {
                        world.gameState = STATE_PAUSE;
                    }
                    // Obsługa akcji (tylko gdy postać nie wykonuje innej akcji)
                    if (p.state == CHAR_STATE_IDLE) {
                        if (event.key.keysym.sym == ctrl.attack1) {
                            p.state = CHAR_STATE_ATK1;
                            p.actionTimer = ATTACK_1_DURATION;
                            p.animFrame = 0;
                        }
                        if (event.key.keysym.sym == ctrl.attack2) {
                            p.state = CHAR_STATE_ATK2;
                            p.actionTimer = ATTACK_2_DURATION;
                            p.animFrame = 0;
                        }
                    }
                }
                // Kontekst: PAUZA
                else if (world.gameState == STATE_PAUSE) {
                    if (event.key.keysym.sym == SDLK_RETURN) {
                        world.gameState = STATE_GAME; // Wznowienie
                    }
                    if (event.key.keysym.sym == SDLK_r) {
                        ResetGame(&p, &world, loadedWidth, loadedHP); // Restart
                        world.gameState = STATE_GAME;
                    }
                    if (event.key.keysym.sym == SDLK_ESCAPE) {
                        quit = 1; // Wyjście z aplikacji
                    }
                }
            }
        }

        // --- AKTUALIZACJA LOGIKI (PHYSICS & LOGIC UPDATE) ---
        if (world.gameState == STATE_GAME) {
            const Uint8* ks = SDL_GetKeyboardState(NULL);
            bool moving = false;

            // Ruch postaci (dozwolony tylko w stanie IDLE)
            if (p.state == CHAR_STATE_IDLE) {
                // Oś Y - Głębokość
                if (ks[ctrl.up]) {
                    // Detekcja kolizji z horyzontem
                    if (p.y > HORIZON_Y - 1) p.y -= PLAYER_SPEED * delta;
                    p.direction = DIR_UP; moving = true;
                }
                if (ks[ctrl.down]) {
                    // Detekcja kolizji z dolną krawędzią
                    if (p.y < SCREEN_HEIGHT - COLLISION_MARGIN_BOTTOM) p.y += PLAYER_SPEED * delta;
                    p.direction = DIR_DOWN; moving = true;
                }
                // Oś X - Horyzontalna
                if (ks[ctrl.left]) {
                    p.x -= PLAYER_SPEED * delta; p.direction = DIR_LEFT; moving = true;
                }
                if (ks[ctrl.right]) {
                    p.x += PLAYER_SPEED * delta; p.direction = DIR_RIGHT; moving = true;
                }
            }

            // System Animacji
            if (p.state > CHAR_STATE_IDLE) {
                // Animacja ataku (czasowa)
                p.animFrame += ANIM_SPEED_ATTACK * delta;
                p.actionTimer -= delta;
                if (p.actionTimer <= 0) { p.state = CHAR_STATE_IDLE; p.animFrame = 0; }
            }
            else if (moving) {
                // Animacja ruchu (zapętlona)
                p.animFrame += ANIM_SPEED_WALK * delta;
                if (p.animFrame >= ANIM_FRAMES_WALK) p.animFrame = 0;
            }
            else {
                p.animFrame = 0; // Reset do klatki statycznej
            }

            // Clamping (Ograniczenie pozycji do granic mapy)
            if (p.x < 0) p.x = 0;
            if (p.x > world.worldWidth - SPRITE_BASE_SIZE) p.x = world.worldWidth - SPRITE_BASE_SIZE;

            // Logika Kamery (Scrolling z histerezą)
            if (p.x + SPRITE_BASE_SIZE > world.cameraX + SCREEN_WIDTH - CAMERA_SCROLL_MARGIN)
                world.cameraX = (p.x + SPRITE_BASE_SIZE) - (SCREEN_WIDTH - CAMERA_SCROLL_MARGIN);

            if (p.x < world.cameraX + CAMERA_SCROLL_MARGIN)
                world.cameraX = p.x - CAMERA_SCROLL_MARGIN;

            // Ograniczenie kamery do wymiarów świata
            if (world.cameraX < 0) world.cameraX = 0;
            if (world.cameraX > world.worldWidth - SCREEN_WIDTH) world.cameraX = world.worldWidth - SCREEN_WIDTH;
        }

        // --- RYSOWANIE (RENDERING) ---
        // Czyszczenie bufora
        SDL_FillRect(screen, NULL, SDL_MapRGB(screen->format, 0, 0, 0));

        // WARSTWA 1: MENU GŁÓWNE
        if (world.gameState == STATE_MENU) {
            SDL_Rect menuRect = { 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT };
            if (menuBG) SDL_BlitScaled(menuBG, NULL, screen, &menuRect);
            else DrawString(screen, 300, 200, "BRAK MENU.BMP", charset);

            if ((int)(SDL_GetTicks() / 500) % 2 == 0) {
                DrawString(screen, SCREEN_WIDTH / 2 - 80, 420, "NACISNIJ N ABY ROZPOCZAC", charset);
            }
        }
        else {
            // WARSTWA 2: ŚWIAT GRY (Renderowana w stanach GAME i PAUSE)

            // A. Renderowanie tła (Tiling Algorithm z Overlappingiem)
            if (background) {
                int bgW = background->w;
                int bgH = SCREEN_HEIGHT;
                for (int i = 0; i < world.worldWidth; i += bgW) {
                    SDL_Rect bgRect = { (int)(i - world.cameraX), 0, bgW + 2, bgH };
                    // Frustum Culling - rysowanie tylko widocznych elementów
                    if (bgRect.x + bgRect.w > 0 && bgRect.x < SCREEN_WIDTH)
                        SDL_BlitScaled(background, NULL, screen, &bgRect);
                }
            }

            // B. Renderowanie Gracza (Sprite Rendering)
            SDL_Surface* curSprite = walkSprite;
            int framesInRow = ANIM_FRAMES_WALK;

            // Wybór spritesheet na podstawie stanu
            if (p.state == CHAR_STATE_ATK1) { curSprite = attackHand; framesInRow = ANIM_FRAMES_ATK1; }
            if (p.state == CHAR_STATE_ATK2) { curSprite = attackCane; framesInRow = ANIM_FRAMES_ATK2; }

            if (curSprite) {
                int frameIdx = (int)p.animFrame % framesInRow;
                SDL_Rect src = { frameIdx * SPRITE_BASE_SIZE, p.direction * SPRITE_BASE_SIZE, SPRITE_BASE_SIZE, SPRITE_BASE_SIZE };

                // Obliczanie perspektywy (Pseudo-3D Projection)
                int currentSize = SPRITE_BASE_SIZE + (int)((p.y - HORIZON_Y) * PERSPECTIVE_FACTOR);
                if (currentSize < SPRITE_MIN_SIZE) currentSize = SPRITE_MIN_SIZE;

                SDL_Rect dst = { (int)(p.x - world.cameraX), (int)p.y, currentSize, currentSize };
                SDL_BlitScaled(curSprite, &src, screen, &dst);
            }

            // C. Renderowanie HUD (Head-Up Display)
            char info[256];

            // Bufory na nazwy klawiszy 
            char keyName1[32];
            char keyName2[32];

            // Pobieramy i  kopiujemy do naszych buforów
            strcpy(keyName1, SDL_GetKeyName(ctrl.attack1));
            strcpy(keyName2, SDL_GetKeyName(ctrl.attack2));
            
            // Formatujemy tekst używając naszych bezpiecznych kopii
            sprintf(info, "HP: %d  Time: %.1f  ATAK1: %s  ATAK2: %s  PUNTY ZREALIZOWANE:1,2,3,4,A,G,J,F" ,
                p.hp,
                world.gameTime,
                keyName1,
                keyName2);

            DrawString(screen, 10, 10, info, charset);
            // WARSTWA 3: OVERLAY PAUZY (Tylko w stanie PAUSE)
            if (world.gameState == STATE_PAUSE) {
                if (stopBG) {
                    // Skalowanie grafiki pauzy na cały viewport
                    SDL_Rect fullScreenRect = { 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT };
                    SDL_BlitScaled(stopBG, NULL, screen, &fullScreenRect);
                }
                else {
                    DrawString(screen, SCREEN_WIDTH / 2 - 20, SCREEN_HEIGHT / 2, "PAUZA", charset);
                }
            }
        }

        // --- WYŚWIETLANIE (PRESENTATION) ---
        SDL_UpdateTexture(scrtex, NULL, screen->pixels, screen->pitch);
        SDL_RenderCopy(renderer, scrtex, NULL, NULL);
        SDL_RenderPresent(renderer);
    }

    // --- ZWALNIANIE ZASOBÓW (GARBAGE COLLECTION) ---
    SDL_FreeSurface(charset); SDL_FreeSurface(menuBG);
    SDL_FreeSurface(background); SDL_FreeSurface(walkSprite);
    SDL_FreeSurface(stopBG);
    SDL_FreeSurface(attackHand); SDL_FreeSurface(attackCane);
    SDL_FreeSurface(screen);
    SDL_DestroyTexture(scrtex); SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}