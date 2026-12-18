#pragma once

struct GLFWwindow;

// Gives the window the application icon (title bar, task bar, Alt+Tab). The icon is embedded into
// the executable; macOS ignores window icons and takes the icon from the application bundle.
void setWindowIcon(GLFWwindow* window);
