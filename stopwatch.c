#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define WINDOW_WIDTH 150
#define WINDOW_HEIGHT 130
#define DATA_FILE "data.txt"
#define FONT_PATH "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"

typedef struct {
    time_t timestamp;
    double elapsed_time;
} ResultEntry;

typedef struct {
    ResultEntry *items;
    size_t count;
    size_t capacity;
} ResultList;

static double get_current_time(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void format_time(double seconds, char *buf, size_t buf_size) {
    if (seconds < 0.0) {
        seconds = 0.0;
    }
    int minutes = (int)(seconds / 60.0);
    double rem_seconds = seconds - (minutes * 60.0);
    int whole_seconds = (int)rem_seconds;
    int milliseconds = (int)((rem_seconds - whole_seconds) * 1000.0);
    if (milliseconds >= 1000) {
        milliseconds = 999;
    }
    snprintf(buf, buf_size, "%02d:%02d.%03d", minutes, whole_seconds, milliseconds);
}

static void results_append(ResultList *list, time_t ts, double elapsed) {
    if (list->count == list->capacity) {
        size_t new_cap = (list->capacity == 0) ? 16 : list->capacity * 2;
        ResultEntry *grown = realloc(list->items, new_cap * sizeof(ResultEntry));
        if (!grown) {
            perror("realloc failed");
            return;
        }
        list->items = grown;
        list->capacity = new_cap;
    }
    list->items[list->count].timestamp = ts;
    list->items[list->count].elapsed_time = elapsed;
    list->count++;
}

static void results_free(ResultList *list) {
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

static bool parse_datetime_utc_or_local(const char *date_str, time_t *out_time) {
    struct tm tm_val;
    memset(&tm_val, 0, sizeof(tm_val));

    int year, month, day, hour, minute, second;
    if (sscanf(date_str, "%d-%d-%d %d:%d:%d", &year, &month, &day, &hour, &minute, &second) != 6) {
        return false;
    }

    tm_val.tm_year = year - 1900;
    tm_val.tm_mon = month - 1;
    tm_val.tm_mday = day;
    tm_val.tm_hour = hour;
    tm_val.tm_min = minute;
    tm_val.tm_sec = second;
    tm_val.tm_isdst = -1;

    time_t t = mktime(&tm_val);
    if (t == (time_t)-1) {
        return false;
    }
    *out_time = t;
    return true;
}

static ResultList load_results(const char *filename) {
    ResultList list = {NULL, 0, 0};
    FILE *f = fopen(filename, "r");
    if (!f) {
        fprintf(stderr, "File not found: %s\n", filename);
        return list;
    }

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0') {
            continue;
        }

        char *comma = strchr(line, ',');
        if (!comma) {
            fprintf(stderr, "Error reading line: %s. Error: missing comma\n", line);
            continue;
        }
        *comma = '\0';
        const char *date_str = line;
        const char *time_str = comma + 1;

        time_t dt;
        char *endptr = NULL;
        double elapsed = strtod(time_str, &endptr);

        if (!parse_datetime_utc_or_local(date_str, &dt) || endptr == time_str || *endptr != '\0') {
            fprintf(stderr, "Error reading line: %s. Error: invalid format\n", line);
            continue;
        }

        results_append(&list, dt, elapsed);
    }

    fclose(f);
    return list;
}

static void save_result(const char *filename, double elapsed_time) {
    time_t now = time(NULL);
    struct tm *tm_now = localtime(&now);
    if (!tm_now) {
        perror("localtime failed");
        return;
    }

    char date_buf[32];
    strftime(date_buf, sizeof(date_buf), "%Y-%m-%d %H:%M:%S", tm_now);

    FILE *f = fopen(filename, "a");
    if (!f) {
        perror("Error opening file for writing");
        return;
    }

    fprintf(f, "%s,%.6f\n", date_buf, elapsed_time);
    fclose(f);
}

static void draw_centered_text(SDL_Renderer *renderer, TTF_Font *font, const char *text, int center_x, int center_y, SDL_Color color) {
    if (!text || text[0] == '\0') {
        return;
    }
    SDL_Surface *surf = TTF_RenderUTF8_Blended(font, text, color);
    if (!surf) {
        return;
    }
    SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, surf);
    if (tex) {
        SDL_Rect dst = {
            center_x - surf->w / 2,
            center_y - surf->h / 2,
            surf->w,
            surf->h
        };
        SDL_RenderCopy(renderer, tex, NULL, &dst);
        SDL_DestroyTexture(tex);
    }
    SDL_FreeSurface(surf);
}

static void draw_time(SDL_Renderer *renderer, TTF_Font *font, double time_value, int y_position, SDL_Color color) {
    char buf[32];
    format_time(time_value, buf, sizeof(buf));
    draw_centered_text(renderer, font, buf, WINDOW_WIDTH / 2, y_position, color);
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init error: %s\n", SDL_GetError());
        return 1;
    }

    if (TTF_Init() != 0) {
        fprintf(stderr, "TTF_Init error: %s\n", TTF_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Window *window = SDL_CreateWindow(
        "stopwatch.c",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        WINDOW_WIDTH,
        WINDOW_HEIGHT,
        SDL_WINDOW_SHOWN
    );
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow error: %s\n", SDL_GetError());
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) {
        fprintf(stderr, "SDL_CreateRenderer error: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    TTF_Font *font = TTF_OpenFont(FONT_PATH, 22);
    if (!font) {
        fprintf(stderr, "TTF_OpenFont error (%s): %s\n", FONT_PATH, TTF_GetError());
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    // Цвета
    SDL_Color white = {255, 255, 255, 255};
    SDL_Color black = {0, 0, 0, 255};
    SDL_Color gray = {200, 200, 200, 255};
    SDL_Color red = {178, 0, 0, 255};
    SDL_Color green = {0, 178, 0, 255};
    SDL_Color light_gray = {220, 220, 220, 255};

    // Кнопка
    SDL_Rect button_rect = {25, 13, 100, 30};
    SDL_Color button_color = light_gray;
    SDL_Color button_text_color = black;
    const char *button_text_str = "Start";

    // Переменные секундомера
    double start_time = 0.0;
    double elapsed_time = 0.0;
    bool running = false;

    bool has_previous_time = false;
    double previous_time = 0.0;

    bool has_progress = false;
    int progress = 0;

    ResultList results = load_results(DATA_FILE);
    if (results.count > 0) {
        previous_time = results.items[results.count - 1].elapsed_time;
        has_previous_time = true;
    }

    bool running_game = true;
    while (running_game) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running_game = false;
            } else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
                SDL_Point click_pt = {event.button.x, event.button.y};
                if (SDL_PointInRect(&click_pt, &button_rect)) {
                    if (!running) {
                        // Запуск секундомера
                        button_color = red;
                        button_text_str = "Stop";
                        button_text_color = white;
                        if (has_previous_time) {
                            has_progress = false;
                        }
                        running = true;
                        start_time = get_current_time();
                    } else {
                        // Остановка секундомера
                        button_text_color = black;
                        button_color = light_gray;
                        button_text_str = "Start";
                        elapsed_time = get_current_time() - start_time;

                        save_result(DATA_FILE, elapsed_time);
                        results_append(&results, time(NULL), elapsed_time);

                        if (has_previous_time) {
                            if (previous_time == 0.0) {
                                progress = 0;
                            } else {
                                double pct = ((elapsed_time - previous_time) / previous_time) * 100.0;
                                progress = (int)pct;
                            }
                            has_progress = true;
                        }

                        previous_time = elapsed_time;
                        has_previous_time = true;
                        running = false;
                    }
                }
            }
        }

        if (running) {
            elapsed_time = get_current_time() - start_time;
        }

        // Отрисовка
        SDL_SetRenderDrawColor(renderer, white.r, white.g, white.b, white.a);
        SDL_RenderClear(renderer);

        // Кнопка
        SDL_SetRenderDrawColor(renderer, button_color.r, button_color.g, button_color.b, button_color.a);
        SDL_RenderFillRect(renderer, &button_rect);
        draw_centered_text(
            renderer,
            font,
            button_text_str,
            button_rect.x + button_rect.w / 2,
            button_rect.y + button_rect.h / 2,
            button_text_color
        );

        // Текущее время
        draw_time(renderer, font, elapsed_time, 60, black);

        // Предыдущее время
        if (has_previous_time) {
            draw_time(renderer, font, previous_time, 80, gray);
        }

        // Прогресс
        if (has_progress) {
            SDL_Color progress_color = (progress > 0) ? green : red;
            char prog_buf[32];
            snprintf(prog_buf, sizeof(prog_buf), "%d%%", progress);
            draw_centered_text(renderer, font, prog_buf, WINDOW_WIDTH / 2, 100, progress_color);
        }

        SDL_RenderPresent(renderer);
    }

    results_free(&results);
    TTF_CloseFont(font);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    TTF_Quit();
    SDL_Quit();

    return 0;
}