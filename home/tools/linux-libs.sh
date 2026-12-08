# Sourced by package-linux.sh and core-folder-linux.sh: which libraries a Linux package or a
# core's folder leaves to the computer it runs on.
# shellcheck shell=bash
# The computer's own (graphics, sound, X11, the C library: package-linux.sh's head says why),
# by the names their files start with.
system_lib='^(ld-linux|libc|libm|libmvec|libpthread|libdl|librt|libutil|libresolv|libanl|libnsl|libBrokenLocale|libGL|libGLX|libEGL|libOpenGL|libGLES[a-zA-Z0-9_]*|libGLdispatch|libvulkan|libgbm|libdrm|libdrm_[a-z]+|libva|libva-[a-z0-9]+|libwayland-[a-z]+|libX11|libX11-xcb|libxcb|libxcb-[a-z0-9-]+|libXext|libXrandr|libXrender|libXi|libXau|libXdmcp|libXfixes|libXcursor|libXinerama|libxshmfence|libXxf86vm|libXRes|libXss|libXtst|libXcomposite|libXdamage|libSM|libICE|libasound|libpulse|libpulse-simple|libpulsecommon-[0-9.]+|libpipewire-[0-9.]+|libjack|libdbus-1|libsystemd|libfontconfig|libfreetype|libexpat)\.so'
# But xcb's utility libraries, which Qt's X11 plugin needs and many computers lack ("xcb-cursor0
# is needed"): they need no more than libxcb itself.
taken_lib='^libxcb-(cursor|icccm|image|keysyms|render-util|util|ewmh)\.so'
