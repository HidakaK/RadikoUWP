/* Visual Studio 用の FAAD2 設定 (HAVE_CONFIG_H を定義したときに libfaad/common.h から読み込まれる)。
   CMakeLists.txt の MSVC 向け設定と同じ内容。mingw の Makefile では -D で同じ値を渡している。 */
#ifndef FAAD2_MSVC_CONFIG_H
#define FAAD2_MSVC_CONFIG_H
#define APPLY_DRC 1
#define HAVE_LRINTF 1
#define PACKAGE_VERSION "2.11.1"
#endif
