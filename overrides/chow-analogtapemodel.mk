CHOW_ANALOGTAPEMODEL_CONF_ENV = MOD_TOOLCHAIN_FILE=$(TOP)/stub/juceaide-host.cmake
# JUCE opens libX11 at run time and copes without it; only the headers are needed
CHOW_ANALOGTAPEMODEL_CXXFLAGS = -I$(BLD)/x11inc -DJUCE_USE_XCURSOR=0 -DJUCE_USE_XINERAMA=0 -DJUCE_USE_XRANDR=0 -DJUCE_USE_XSHM=0 -DJUCE_ALSA=0 -DJUCE_JACK=0
# a finished JUCE thread may still be returning through this code, so never unmap it
CHOW_ANALOGTAPEMODEL_LDFLAGS = -Wl,-z,nodelete
