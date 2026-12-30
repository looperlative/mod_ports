# a finished JUCE thread may still be returning through this code, so never unmap it
CHOW_CENTAUR_LDFLAGS = -Wl,-z,nodelete
