/*
 * Список приложений PIP OS.
 * Чтобы добавить своё приложение:
 *   1) создайте папку apps/<имя>/ с файлом, где объявлен const pip_app_t <имя>_app;
 *   2) допишите его сюда — иконка появится на домашнем экране.
 */
#include "pip_os.h"

extern const pip_app_t tvmouse_app;
extern const pip_app_t level_app;
extern const pip_app_t settings_app;
extern const pip_app_t about_app;

const pip_app_t *const pip_apps[] = {
    &tvmouse_app,
    &level_app,
    &settings_app,
    &about_app,
};

const size_t pip_apps_count = sizeof(pip_apps) / sizeof(pip_apps[0]);
