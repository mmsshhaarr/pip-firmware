/*
 * Списки приложений PIP OS (в таком порядке они стоят на экранах).
 *   pip_apps  — экран «Приложения»;
 *   pip_games — экран «Игры».
 * Умные устройства (лампы и т. п.) — на экране «Дом», список в apps/home/home.c.
 * Чтобы добавить своё приложение:
 *   1) создайте папку apps/<имя>/ с файлом, где объявлен const pip_app_t <имя>_app;
 *   2) допишите его в нужный список ниже — иконка появится на экране.
 */
#include "pip_os.h"

extern const pip_app_t assistant_app;
extern const pip_app_t tvmouse_app;
extern const pip_app_t remote_app;
extern const pip_app_t maze_app;
extern const pip_app_t flight_app;
extern const pip_app_t arcade_app;
extern const pip_app_t runner_app;
extern const pip_app_t patrol_app;
extern const pip_app_t snowfight_app;
extern const pip_app_t race_app;
extern const pip_app_t ttt_app;
extern const pip_app_t snake_app;
extern const pip_app_t pong_app;
extern const pip_app_t reaction_app;
extern const pip_app_t simon_app;
extern const pip_app_t g2048_app;
extern const pip_app_t level_app;
extern const pip_app_t settings_app;
extern const pip_app_t about_app;

const pip_app_t *const pip_apps[] = {
#if PIP_ENABLE_ASSISTANT
    &assistant_app,
#endif
    &tvmouse_app,
    &remote_app,
    &level_app,
    &settings_app,
    &about_app,
};

const size_t pip_apps_count = sizeof(pip_apps) / sizeof(pip_apps[0]);

const pip_app_t *const pip_games[] = {
    &arcade_app,
    &runner_app,
    &flight_app,
    &patrol_app,
    &snowfight_app,
    &race_app,
    &g2048_app,
    &maze_app,
    &ttt_app,
    &snake_app,
    &pong_app,
    &reaction_app,
    &simon_app,
};

const size_t pip_games_count = sizeof(pip_games) / sizeof(pip_games[0]);
