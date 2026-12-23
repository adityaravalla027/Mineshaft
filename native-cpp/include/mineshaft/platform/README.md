# Platform module contract

GLFW 3.4+ provides the native window, keyboard, mouse, controller and surface. Platform code translates inputs into immutable timestamped commands. OS paths, crash reporting, monotonic clock and window lifecycle are isolated here. No platform headers may be included from world storage or simulation modules.
