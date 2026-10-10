#pragma once
// Stands in for libappindicator's header, so that traypp compiles without either AppIndicator library.
// The functions traypp uses are loaded at run time from Ayatana AppIndicator or libappindicator, whichever
// is installed (src/AppIndicatorLoader.cpp). Both have this API, and the enum values match theirs.
#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef struct _AppIndicator AppIndicator;

typedef enum
{
	APP_INDICATOR_CATEGORY_APPLICATION_STATUS,
	APP_INDICATOR_CATEGORY_COMMUNICATIONS,
	APP_INDICATOR_CATEGORY_SYSTEM_SERVICES,
	APP_INDICATOR_CATEGORY_HARDWARE,
	APP_INDICATOR_CATEGORY_OTHER
} AppIndicatorCategory;

typedef enum
{
	APP_INDICATOR_STATUS_PASSIVE,
	APP_INDICATOR_STATUS_ACTIVE,
	APP_INDICATOR_STATUS_ATTENTION
} AppIndicatorStatus;

// Renamed so they never clash with the real library's symbols
#define app_indicator_new sp_app_indicator_new
#define app_indicator_set_status sp_app_indicator_set_status
#define app_indicator_set_menu sp_app_indicator_set_menu

// Returns nullptr if neither library is installed. The others then do nothing.
AppIndicator* app_indicator_new(const gchar* id, const gchar* icon_name, AppIndicatorCategory category);
void app_indicator_set_status(AppIndicator* self, AppIndicatorStatus status);
void app_indicator_set_menu(AppIndicator* self, GtkMenu* menu);

G_END_DECLS
