cmake_minimum_required(VERSION 3.16)
project(Musify C)

# Build for PSP:
#   psp-cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
# Build the desktop test version (needs SDL2, SDL2_ttf, SDL2_image):
#   cmake -B build-desktop && cmake --build build-desktop

add_executable(musify src/app.c src/gfx.c src/library.c src/player.c src/audio.c src/lyrics.c src/playlists.c)
target_include_directories(musify PRIVATE src)

if(PSP)
  target_compile_options(musify PRIVATE -O2 -G0 -Wall -Wno-misleading-indentation)
  target_compile_definitions(musify PRIVATE SDL_MAIN_HANDLED)
  target_include_directories(musify PRIVATE ${PSPDEV}/psp/include/SDL2)
  target_link_libraries(musify PRIVATE
    SDL2_ttf harfbuzz freetype bz2 SDL2_image jpeg png16 z SDL2 GL
    pspvram pspaudio pspvfpu pspdisplay pspgu pspge psphprm pspctrl psppower psprtc m)
  create_pbp_file(
    TARGET musify
    SFO_PATH ${CMAKE_SOURCE_DIR}/assets/PARAM.SFO   # pre-built with sorted keys (tools/make_sfo.py)
    ICON_PATH ${CMAKE_SOURCE_DIR}/assets/ICON0.PNG
    BACKGROUND_PATH ${CMAKE_SOURCE_DIR}/assets/PIC1.PNG
  )
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL REQUIRED sdl2 SDL2_ttf SDL2_image)
  target_include_directories(musify PRIVATE ${SDL_INCLUDE_DIRS})
  target_link_libraries(musify PRIVATE ${SDL_LIBRARIES} m)
endif()
