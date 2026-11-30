call ..\.nel\path_config.bat
if not defined RC_SIGNTOOL_SHA1 echo NOTE: SignTool Sha1 is not set in .nel\config.json, the files are not signed

rem The Qt of the package, checked before anything is copied: the one the tools are built with, Qt 6 when the
rem externals have it, else Qt 5 (Toolchain/Native/Qt), as the cache of the tools tree names it (WITH_QT6 or WITH_QT5
rem on, and its Qt6Core_DIR or Qt5Core_DIR), which is the Qt whose plugins path_config.bat names (RC_QT_PLUGIN_DIR);
rem its style of the native look (qmodernwindowsstyle from Qt 6.7 on, qwindowsvistastyle before), and in Qt 6 its TLS
rem backend for the https reports of crash_report (on the TLS of the system, else OpenSSL, which loads OpenSSL 3)
set "RC_TOOLS_CACHE=%RC_ROOT%\build_win32\tools\CMakeCache.txt"
set "RC_QT_MAJOR="
set "RC_QT_CORE_DIR="
if not exist "%RC_TOOLS_CACHE%" goto :qtnocache
findstr /b /c:"WITH_QT6:BOOL=ON" "%RC_TOOLS_CACHE%" > nul && set "RC_QT_MAJOR=6"
findstr /b /c:"WITH_QT5:BOOL=ON" "%RC_TOOLS_CACHE%" > nul && set "RC_QT_MAJOR=%RC_QT_MAJOR%5"
if "%RC_QT_MAJOR%"=="65" goto :qtboth
if not defined RC_QT_MAJOR goto :qtnone
for /f "tokens=1,* delims==" %%A in ('findstr /b /c:"Qt%RC_QT_MAJOR%Core_DIR:PATH=" "%RC_TOOLS_CACHE%"') do set "RC_QT_CORE_DIR=%%B"
if not defined RC_QT_CORE_DIR goto :qtnone
if "%RC_QT_CORE_DIR:~-9%"=="-NOTFOUND" goto :qtnone
for %%I in ("%RC_QT_CORE_DIR:/=\%\..\..\..") do set "RC_QT_DIR=%%~fI"
set "RC_QT_BIN_DIR=%RC_QT_DIR%\bin"
if not exist "%RC_QT_BIN_DIR%\Qt%RC_QT_MAJOR%Core.dll" goto :qtmissing
for %%I in ("%RC_QT_PLUGIN_DIR%") do set "RC_QT_PLUGIN_DIR_FULL=%%~fI"
if /i not "%RC_QT_DIR%\plugins"=="%RC_QT_PLUGIN_DIR_FULL%" goto :qtother
set "RC_QT_STYLE="
if exist "%RC_QT_PLUGIN_DIR%\styles\qwindowsvistastyle.dll" set "RC_QT_STYLE=qwindowsvistastyle"
if exist "%RC_QT_PLUGIN_DIR%\styles\qmodernwindowsstyle.dll" set "RC_QT_STYLE=qmodernwindowsstyle"
if not defined RC_QT_STYLE goto :qtnostyle
set "RC_QT_TLS="
if "%RC_QT_MAJOR%"=="5" goto :qtok
if exist "%RC_QT_PLUGIN_DIR%\tls\qopensslbackend.dll" set "RC_QT_TLS=qopensslbackend"
if exist "%RC_QT_PLUGIN_DIR%\tls\qschannelbackend.dll" set "RC_QT_TLS=qschannelbackend"
if not defined RC_QT_TLS goto :qtnotls
goto :qtok
:qtnocache
echo ERROR: the tools are not configured, there is no "%RC_TOOLS_CACHE%": configure and build them, code_configure_rebuild_all.bat
goto :qtstop
:qtnone
echo ERROR: the cache of the tools tree "%RC_TOOLS_CACHE%" names no Qt it found (WITH_QT6 or WITH_QT5 on, and its Qt6Core_DIR or Qt5Core_DIR): run _configure.bat, then build the tools, code_build_game_dev.bat
goto :qtstop
:qtboth
echo ERROR: the tools tree has WITH_QT5 and WITH_QT6 on together, "%RC_TOOLS_CACHE%": configure and build the tools again, code_configure_rebuild_all.bat
goto :qtstop
:qtmissing
echo ERROR: the tools are built with the Qt of "%RC_QT_DIR%", which has no Qt%RC_QT_MAJOR%Core.dll: run _configure.bat, which configures the tools anew with the Qt of the externals, then build the tools, code_build_game_dev.bat
goto :qtstop
:qtother
echo ERROR: the tools are built with the Qt of "%RC_QT_DIR%", path_config.bat names the plugins of "%RC_QT_PLUGIN_DIR%": run _configure.bat, which configures the tools anew with the Qt of the configuration, then build the tools, code_build_game_dev.bat
goto :qtstop
:qtnostyle
echo ERROR: "%RC_QT_PLUGIN_DIR%\styles" has no Windows style, qmodernwindowsstyle.dll or qwindowsvistastyle.dll: the tools of the package would have the plain look
goto :qtstop
:qtnotls
echo ERROR: "%RC_QT_PLUGIN_DIR%\tls" has no TLS backend, qschannelbackend.dll or qopensslbackend.dll: the tools of the package that link Qt Network would have no https
:qtstop
echo The package is not made, nel_tools_win_x64 is left as it was.
pause
exit 1
:qtok

rmdir /s /q nel_tools_win_x64
if %errorlevel% neq 0 pause
mkdir nel_tools_win_x64
cd nel_tools_win_x64

rem ???
copy "%RC_ROOT%\build_win32\tools\bin\Release\crash_log_analyser.exe" "crash_log_analyser.exe"

rem copy "%RC_ROOT%\build_win32\tools\bin\Release\branch_patcher.exe" "branch_patcher.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\message_box.exe" "message_box.exe"
rem copy "%RC_ROOT%\build_win32\tools\bin\Release\multi_cd_setup_fix.exe" "multi_cd_setup_fix.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\file_info.exe" "file_info.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\anim_builder.exe" "anim_builder.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\animation_set_builder.exe" "animation_set_builder.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_clod_bank.exe" "build_clod_bank.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_clodtex.exe" "build_clodtex.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_coarse_mesh.exe" "build_coarse_mesh.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_far_bank.exe" "build_far_bank.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_interface.exe" "build_interface.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\unbuild_interface.exe" "unbuild_interface.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_shadow_skin.exe" "build_shadow_skin.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_smallbank.exe" "build_smallbank.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\get_neighbors.exe" "get_neighbors.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\hls_bank_maker.exe" "hls_bank_maker.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\ig_add.exe" "ig_add.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\ig_elevation.exe" "ig_elevation.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\ig_info.exe" "ig_info.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\ig_lighter.exe" "ig_lighter.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\lightmap_optimizer.exe" "lightmap_optimizer.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\panoply_maker.exe" "panoply_maker.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\tga2dds.exe" "tga2dds.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\tga_cut.exe" "tga_cut.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\tga_resize.exe" "tga_resize.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\tile_edit.exe" "tile_edit.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\zone_check_bind.exe" "zone_check_bind.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\zone_dependencies.exe" "zone_dependencies.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\zone_dump.exe" "zone_dump.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\zone_ig_lighter.exe" "zone_ig_lighter.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\zone_lighter.exe" "zone_lighter.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\zone_welder.exe" "zone_welder.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\zone_elevation.exe" "zone_elevation.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\memlog.exe" "memlog.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\bnp_make.exe" "bnp_make.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\snp_make.exe" "snp_make.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\data_mirror.exe" "data_mirror.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\disp_sheet_id.exe" "disp_sheet_id.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\exec_timeout.exe" "exec_timeout.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\extract_filename.exe" "extract_filename.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\lock.exe" "lock.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\log_analyser.exe" "log_analyser.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\extract_warnings_r.dll" "extract_warnings_r.dll"
copy "%RC_ROOT%\build_win32\tools\bin\Release\make_sheet_id.exe" "make_sheet_id.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\words_dic.exe" "words_dic.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\xml_packer.exe" "xml_packer.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\build_ig_boxes.exe" "build_ig_boxes.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_indoor_rbank.exe" "build_indoor_rbank.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_rbank.exe" "build_rbank.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\georges2csv.exe" "georges2csv.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\build_sound.exe" "build_sound.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_soundbank.exe" "build_soundbank.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\build_samplebank.exe" "build_samplebank.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\cluster_viewer.exe" "cluster_viewer.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\zviewer.exe" "zviewer.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\object_viewer.exe" "object_viewer.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\object_viewer_dll_r.dll" "object_viewer_dll_r.dll"

copy "%RC_ROOT%\build_win32\tools\bin\Release\logic_editor.exe" "logic_editor.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\logic_editor_dll_r.dll" "logic_editor_dll_r.dll"

copy "%RC_ROOT%\build_win32\tools\bin\Release\mesh_export.exe" "mesh_export.exe"

rem the export tools of the .max files, which nl_material_editor runs beside itself (File > Export Scene, Save As glTF)
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_shape.exe" "pipeline_max_export_shape.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_skel.exe" "pipeline_max_export_skel.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_anim.exe" "pipeline_max_export_anim.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_swt.exe" "pipeline_max_export_swt.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_ig.exe" "pipeline_max_export_ig.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_cmb.exe" "pipeline_max_export_cmb.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_pacs_prim.exe" "pipeline_max_export_pacs_prim.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_veget.exe" "pipeline_max_export_veget.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_zone.exe" "pipeline_max_export_zone.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_clod.exe" "pipeline_max_export_clod.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\pipeline_max_export_gltf.exe" "pipeline_max_export_gltf.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\shape_lightmapper.exe" "shape_lightmapper.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\shapes_exporter.exe" "shapes_exporter.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\shape2obj.exe" "shape2obj.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\nl_probe_timers.exe" "nl_probe_timers.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\textures_optimizer.exe" "textures_optimizer.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\textures_tool.exe" "textures_tool.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\nl_panoply_preview.exe" "nl_panoply_preview.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\nl_material_editor.exe" "nl_material_editor.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\crash_report.exe" "crash_report.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\tile_edit_qt.exe" "tile_edit_qt.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\words_dic_qt.exe" "words_dic_qt.exe"
copy "%RC_ROOT%\build_win32\tools\bin\Release\message_box_qt.exe" "message_box_qt.exe"

copy "%RC_ROOT%\build_win32\tools\bin\Release\nel_drv_direct3d_win_r.dll" "nel_drv_direct3d_win_r.dll"
copy "%RC_ROOT%\build_win32\tools\bin\Release\nel_drv_opengl_win_r.dll" "nel_drv_opengl_win_r.dll"
copy "%RC_ROOT%\build_win32\tools\bin\Release\nel_drv_opengl3_win_r.dll" "nel_drv_opengl3_win_r.dll"
copy "%RC_ROOT%\build_win32\tools\bin\Release\nel_drv_openal_win_r.dll" "nel_drv_openal_win_r.dll"
copy "%RC_ROOT%\build_win32\tools\bin\Release\nel_drv_fmod_win_r.dll" "nel_drv_fmod_win_r.dll"
copy "%RC_ROOT%\build_win32\tools\bin\Release\nel_drv_xaudio2_win_r.dll" "nel_drv_xaudio2_win_r.dll"
copy "%RC_ROOT%\build_win32\tools\bin\Release\nel_drv_dsound_win_r.dll" "nel_drv_dsound_win_r.dll"

if defined RC_SIGNTOOL_SHA1 "%RC_SIGNTOOL_EXE%" sign /sha1 %RC_SIGNTOOL_SHA1% /v /fd sha256 /tr %RC_SIGNTOOL_TIMESTAMP% /td sha256 "*.exe"
if defined RC_SIGNTOOL_SHA1 "%RC_SIGNTOOL_EXE%" sign /sha1 %RC_SIGNTOOL_SHA1% /v /fd sha256 /tr %RC_SIGNTOOL_TIMESTAMP% /td sha256 "*.dll"

copy "%RC_ROOT%\code\nel\tools\3d\build_clod_bank\config_example.cfg" "build_clod_bank_config_example.cfg"
copy "%RC_ROOT%\code\nel\tools\3d\build_clod_bank\path_config_example.cfg" "build_clod_bank_path_config_example.cfg"
copy "%RC_ROOT%\code\nel\tools\3d\build_coarse_mesh\build.cfg" "build_coarse_mesh.cfg"
copy "%RC_ROOT%\code\nel\tools\pacs\build_ig_boxes\build_ig_boxes.cfg" "build_ig_boxes.cfg"
copy "%RC_ROOT%\code\nel\tools\pacs\build_indoor_rbank\build_indoor_rbank.cfg" "build_indoor_rbank.cfg"
copy "%RC_ROOT%\code\nel\tools\pacs\build_rbank\build_rbank.cfg" "build_rbank.cfg"
copy "%RC_ROOT%\code\nel\tools\misc\data_mirror\config.cfg" "data_mirror.cfg"
copy "%RC_ROOT%\code\nel\tools\3d\ig_lighter\config.cfg" "ig_lighter.cfg"
copy "%RC_ROOT%\code\nel\tools\misc\make_sheet_id\make_sheet_id.cfg" "make_sheet_id.cfg"
copy "%RC_ROOT%\code\nel\tools\3d\object_viewer\object_viewer.cfg" "object_viewer.cfg"
copy "%RC_ROOT%\code\nel\tools\3d\panoply_maker\panoply.cfg" "panoply.cfg"
copy "%RC_ROOT%\code\nel\tools\misc\words_dic\words_dic.cfg" "words_dic.cfg"
copy "%RC_ROOT%\code\nel\tools\3d\zone_lighter\zone_lighter.cfg" "zone_lighter.cfg"
copy "%RC_ROOT%\code\nel\tools\3d\zone_welder\zwelder.cfg" "zwelder.cfg"
copy "%RC_ROOT%\code\nel\tools\3d\zviewer\zviewer.cfg" "zviewer.cfg"

copy "C:\2026q4_external_v143_x64\ogg\bin\ogg.dll" "ogg.dll"
copy "C:\2026q4_external_v143_x64\libpng\bin\libpng16.dll" "libpng16.dll"
copy "C:\2026q4_external_v143_x64\vorbis\bin\vorbis.dll" "vorbis.dll"
copy "C:\2026q4_external_v143_x64\vorbis\bin\vorbisfile.dll" "vorbisfile.dll"
copy "C:\2026q4_external_v143_x64\libjpeg\bin\jpeg62.dll" "jpeg62.dll"
copy "C:\2026q4_external_v143_x64\giflib\bin\gif.dll" "gif.dll"
copy "C:\2026q4_external_v143_x64\libxml2\bin\libxml2.dll" "libxml2.dll"
copy "C:\2026q4_external_v143_x64\zlib\bin\libz.dll" "libz.dll"
copy "C:\2026q4_external_v143_x64\freetype\bin\freetype.dll" "freetype.dll"
copy "C:\2026q4_external_v143_x64\openal-soft\bin\OpenAL32.dll" "OpenAL32.dll"
copy "C:\2026q4_external_v143_x64\assimp\bin\assimp.dll" "assimp.dll"
rem copy "C:\2026q4_external_v143_x64\openssl\bin\libssl-3-x64.dll" "libssl-3-x64.dll"
rem copy "C:\2026q4_external_v143_x64\openssl\bin\libcrypto-3-x64.dll" "libcrypto-3-x64.dll"
rem copy "C:\2026q4_external_v143_x64\curl\bin\libcurl.dll" "libcurl.dll"

rem the libraries the Qt tools import, and the TLS backend in Qt 6; Qt 6 needs Windows 10 or later, its core library
rem uses the ICU of the system
if "%RC_QT_MAJOR%"=="5" goto :qt5
copy "%RC_QT_BIN_DIR%\Qt6Core.dll" "Qt6Core.dll"
copy "%RC_QT_BIN_DIR%\Qt6Gui.dll" "Qt6Gui.dll"
copy "%RC_QT_BIN_DIR%\Qt6Widgets.dll" "Qt6Widgets.dll"
copy "%RC_QT_BIN_DIR%\Qt6Network.dll" "Qt6Network.dll"
rmdir /s /q tls
mkdir tls
copy "%RC_QT_PLUGIN_DIR%\tls\%RC_QT_TLS%.dll" "tls\%RC_QT_TLS%.dll"
if "%RC_QT_TLS%"=="qopensslbackend" copy "C:\2026q4_external_v143_x64\openssl\bin\libssl-3-x64.dll" "libssl-3-x64.dll"
if "%RC_QT_TLS%"=="qopensslbackend" copy "C:\2026q4_external_v143_x64\openssl\bin\libcrypto-3-x64.dll" "libcrypto-3-x64.dll"
goto :qtplugins

:qt5
copy "%RC_QT_BIN_DIR%\Qt5Core.dll" "Qt5Core.dll"
copy "%RC_QT_BIN_DIR%\Qt5Gui.dll" "Qt5Gui.dll"
copy "%RC_QT_BIN_DIR%\Qt5Test.dll" "Qt5Test.dll"
copy "%RC_QT_BIN_DIR%\Qt5Xml.dll" "Qt5Xml.dll"
copy "%RC_QT_BIN_DIR%\Qt5Widgets.dll" "Qt5Widgets.dll"
copy "%RC_QT_BIN_DIR%\Qt5Network.dll" "Qt5Network.dll"
copy "%RC_QT_BIN_DIR%\Qt5PrintSupport.dll" "Qt5PrintSupport.dll"
copy "%RC_QT_BIN_DIR%\libGLESv2.dll" "libGLESv2.dll"
copy "%RC_QT_BIN_DIR%\libEGL.dll" "libEGL.dll"

:qtplugins
rmdir /s /q platforms
mkdir platforms
cd platforms
copy "%RC_QT_PLUGIN_DIR%\platforms\qwindows.dll" "qwindows.dll"
rem the load child of nl_material_editor runs on the offscreen platform
copy "%RC_QT_PLUGIN_DIR%\platforms\qoffscreen.dll" "qoffscreen.dll"
cd ..

rmdir /s /q styles
mkdir styles
cd styles
copy "%RC_QT_PLUGIN_DIR%\styles\%RC_QT_STYLE%.dll" "%RC_QT_STYLE%.dll"
cd ..

rmdir /s /q imageformats
mkdir imageformats
cd imageformats
rem the window icon of crash_report
copy "%RC_QT_PLUGIN_DIR%\imageformats\qico.dll" "qico.dll"
copy "%RC_QT_PLUGIN_DIR%\imageformats\qjpeg.dll" "qjpeg.dll"
copy "%RC_QT_PLUGIN_DIR%\imageformats\qgif.dll" "qgif.dll"
copy "%RC_QT_PLUGIN_DIR%\imageformats\qtga.dll" "qtga.dll"
copy "%RC_QT_PLUGIN_DIR%\imageformats\qwbmp.dll" "qwbmp.dll"
copy "%RC_QT_PLUGIN_DIR%\imageformats\qtiff.dll" "qtiff.dll"
copy "%RC_QT_PLUGIN_DIR%\imageformats\qwebp.dll" "qwebp.dll"
cd ..

cd ..

exit

