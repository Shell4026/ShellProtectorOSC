#pragma once

// Loads the AppIndicator library traypp uses for the tray icon on Linux (see external/appindicator)
namespace AppIndicatorLoader
{
	// False if neither libayatana-appindicator3 nor libappindicator3 is installed. There is no tray icon then.
	bool IsAvailable();
}
