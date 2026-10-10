#if __linux__
#include "AppIndicatorLoader.h"

#include <libappindicator/app-indicator.h>
#include <dlfcn.h>

namespace
{
	struct Functions
	{
		AppIndicator* (*create)(const gchar*, const gchar*, AppIndicatorCategory) = nullptr;
		void (*setStatus)(AppIndicator*, AppIndicatorStatus) = nullptr;
		void (*setMenu)(AppIndicator*, GtkMenu*) = nullptr;
	};

	template<typename T>
	bool LoadFunction(void* library, const char* name, T& function)
	{
		function = reinterpret_cast<T>(dlsym(library, name));
		return function != nullptr;
	}

	auto Load() -> const Functions&
	{
		static const Functions functions = []
		{
			// Ayatana first: most distributions moved to it, and some keep libappindicator only for old programs
			for (const char* name : { "libayatana-appindicator3.so.1", "libappindicator3.so.1" })
			{
				void* library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
				if (library == nullptr)
					continue;

				Functions loaded;
				if (LoadFunction(library, "app_indicator_new", loaded.create) &&
					LoadFunction(library, "app_indicator_set_status", loaded.setStatus) &&
					LoadFunction(library, "app_indicator_set_menu", loaded.setMenu))
					return loaded; // Stays loaded until the program ends
				dlclose(library);
			}
			return Functions{};
		}();
		return functions;
	}
}

bool AppIndicatorLoader::IsAvailable()
{
	return Load().create != nullptr;
}

AppIndicator* app_indicator_new(const gchar* id, const gchar* icon_name, AppIndicatorCategory category)
{
	const auto& functions = Load();
	return functions.create != nullptr ? functions.create(id, icon_name, category) : nullptr;
}

void app_indicator_set_status(AppIndicator* self, AppIndicatorStatus status)
{
	if (self != nullptr)
		Load().setStatus(self, status);
}

void app_indicator_set_menu(AppIndicator* self, GtkMenu* menu)
{
	if (self != nullptr)
		Load().setMenu(self, menu);
}
#endif
