# radiko XP クライアント: mingw-w64 (i686) でビルドする
#   make            -> build/RadikoXP.exe
#   make dist       -> dist/ に exe・cacert.pem・radiko.chm をまとめる (XP で使えない API が無いかも確認)
#   make checkxp    -> exe が XP に無い API をインポートしていないか確認する
# 必要なもの:
#   Ubuntu/Debian: sudo apt install mingw-w64 fp-utils
#   Fedora:        sudo dnf install mingw32-gcc-c++ mingw32-winpthreads-static fpc
#   (fp-utils / fpc は chmcmd (ヘルプのコンパイル) 用。無ければヘルプを省略する)
CROSS   ?= i686-w64-mingw32-
CC      := $(CROSS)gcc
CXX     := $(CROSS)g++
WINDRES := $(CROSS)windres
BUILD   ?= build

ifeq ($(shell command -v $(CXX) 2>/dev/null),)
ifeq ($(filter clean,$(MAKECMDGOALS)),)
$(error $(CXX) が見つかりません。32 ビット Windows 用の mingw-w64 クロス コンパイラーを入れてください \
  (Fedora: sudo dnf install mingw32-gcc-c++ mingw32-winpthreads-static / Ubuntu: sudo apt install mingw-w64))
endif
endif

XPDEFS   := -D_WIN32_WINNT=0x0501 -DWINVER=0x0501 -D_WIN32_IE=0x0600 -DUNICODE -D_UNICODE
ARCH     := -march=i686
CFLAGS   := -O2 $(ARCH) $(XPDEFS)
CXXFLAGS := -O2 $(ARCH) $(XPDEFS) -std=gnu++11 -Wall -Wno-unknown-pragmas -Wno-missing-braces \
            -Ithird_party/faad2/include -Ithird_party/mbedtls/include
LDFLAGS  := -municode -mwindows -static -static-libgcc -static-libstdc++
LIBS     := -lcomctl32 -lgdiplus -lws2_32 -lwinmm -ladvapi32 -lole32 -loleaut32 -lgdi32 -luser32 -lshell32 -lcomdlg32

FAAD_DEFS := -DAPPLY_DRC -DHAVE_INTTYPES_H=1 -DHAVE_MEMCPY=1 -DHAVE_STRING_H=1 -DHAVE_STRINGS_H=1 \
             -DHAVE_SYS_STAT_H=1 -DHAVE_SYS_TYPES_H=1 -DSTDC_HEADERS=1 -DPACKAGE_VERSION="\"2.11.1\"" \
             -DHAVE_LRINTF=1 -Ithird_party/faad2/include -Ithird_party/faad2/libfaad

FAAD_SRC   := $(wildcard third_party/faad2/libfaad/*.c)
MBED_SRC   := $(wildcard third_party/mbedtls/library/*.c)
APP_SRC    := $(wildcard src/*.cpp)

FAAD_OBJ := $(patsubst third_party/faad2/libfaad/%.c,$(BUILD)/faad/%.o,$(FAAD_SRC))
MBED_OBJ := $(patsubst third_party/mbedtls/library/%.c,$(BUILD)/mbedtls/%.o,$(MBED_SRC))
APP_OBJ  := $(patsubst src/%.cpp,$(BUILD)/app/%.o,$(APP_SRC))
RES_OBJ  := $(BUILD)/app/app_res.o

CHMCMD   ?= $(shell command -v chmcmd 2>/dev/null)
# 拡張子で選ぶ (Windows からコピーしたときにできる "名前:Zone.Identifier" を拾わないように)
HELP_SRC := $(wildcard help/*.hhp help/*.hhc help/*.hhk help/*.htm help/*.css)

all: $(BUILD)/RadikoXP.exe $(if $(CHMCMD),$(BUILD)/radiko.chm)

# ヘルプ: 原稿は UTF-8。日本語版 XP の HTML ヘルプ ビューアー向けに Shift_JIS (CP932) にして chmcmd でコンパイルする
$(BUILD)/radiko.chm: $(HELP_SRC)
	@mkdir -p $(BUILD)/help
	for f in $(HELP_SRC); do \
	  case "$$f" in *.css) cp "$$f" $(BUILD)/help/ ;; \
	  *) sed 's/charset=utf-8/charset=Shift_JIS/' "$$f" | iconv -f UTF-8 -t CP932 > $(BUILD)/help/$$(basename "$$f") ;; esac; \
	done
	cd $(BUILD)/help && $(CHMCMD) radiko.hhp >/dev/null && mv radiko.chm ..

$(BUILD)/RadikoXP.exe: $(APP_OBJ) $(RES_OBJ) $(BUILD)/libfaad.a $(BUILD)/libmbedtls.a
	$(CXX) $(CXXFLAGS) -o $@ $(APP_OBJ) $(RES_OBJ) $(BUILD)/libfaad.a $(BUILD)/libmbedtls.a $(LDFLAGS) $(LIBS)

$(BUILD)/libfaad.a: $(FAAD_OBJ)
	$(CROSS)ar rcs $@ $^
$(BUILD)/libmbedtls.a: $(MBED_OBJ)
	$(CROSS)ar rcs $@ $^

$(BUILD)/faad/%.o: third_party/faad2/libfaad/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(FAAD_DEFS) -w -c $< -o $@
$(BUILD)/mbedtls/%.o: third_party/mbedtls/library/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Ithird_party/mbedtls/include -w -c $< -o $@
$(BUILD)/app/%.o: src/%.cpp src/*.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(RES_OBJ): res/app.rc src/resource.h res/app.manifest res/*.bmp res/app.ico
	@mkdir -p $(dir $@)
	$(WINDRES) -c 65001 -I res -I src $(XPDEFS) res/app.rc -O coff -o $@

# XP (NT 5.1) の DLL に無い主な関数。ツールチェーンによってはランタイムがこれらをインポートする
VISTA_APIS := InitializeConditionVariable SleepConditionVariableCS SleepConditionVariableSRW WakeConditionVariable \
  WakeAllConditionVariable InitializeSRWLock AcquireSRWLockExclusive AcquireSRWLockShared ReleaseSRWLockExclusive \
  ReleaseSRWLockShared TryAcquireSRWLockExclusive InitOnceExecuteOnce InitOnceBeginInitialize GetTickCount64 \
  GetThreadId GetProcessId FlsAlloc FlsFree FlsGetValue FlsSetValue CreateEventExW CreateMutexExW \
  CreateSemaphoreExW GetSystemTimePreciseAsFileTime GetCurrentProcessorNumber CompareStringEx LCMapStringEx \
  GetLocaleInfoEx GetUserDefaultLocaleName SetThreadStackGuarantee QueryFullProcessImageNameW CancelIoEx \
  GetFileInformationByHandleEx SetFileInformationByHandle InterlockedCompareExchange64 inet_pton inet_ntop \
  WSAPoll _vsnprintf_s vsnprintf_s _snprintf_s sprintf_s _wfopen_s fopen_s

checkxp: $(BUILD)/RadikoXP.exe
	@$(CROSS)objdump -p $< > $(BUILD)/imports.txt
	@bad=0; for f in $(VISTA_APIS); do \
	  if grep -Eq "^[[:space:]]+[0-9a-f]+[[:space:]]+[0-9]+[[:space:]]+$$f$$" $(BUILD)/imports.txt; then \
	    echo "XP に無い関数をインポートしています: $$f"; bad=1; fi; done; \
	  if [ $$bad = 0 ]; then echo "checkxp: XP で使えない関数のインポートはありません"; else exit 1; fi

dist: all checkxp
	@mkdir -p dist
	cp $(BUILD)/RadikoXP.exe dist/
	cp res/cacert.pem dist/
	[ -f $(BUILD)/radiko.chm ] && cp $(BUILD)/radiko.chm dist/ || true

clean:
	rm -rf $(BUILD) dist

.PHONY: all dist clean checkxp
