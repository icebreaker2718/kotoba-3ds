# Native build of the plugin core for testing on a PC (no devkitPro needed).
#   make DICT=../dict.bin
CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -fno-exceptions -fno-rtti -fsanitize=address,undefined -fno-sanitize=shift
CORE := $(wildcard ../plugin/Sources/core/*.cpp)
DICT ?= ../dict.bin
LDLIBS := libvocr.a -lm -lpthread
CFLAGS_VOCR := -std=c99 -O2 -ffp-contract=off -DVOCR_PROF=kt_vocr_prof -fsanitize=address,undefined -fno-sanitize=shift
CXXFLAGS += -I../plugin/Includes/vocr
VOCR_SRC := $(wildcard ../plugin/Sources/vocr/*.c)

# the OCR runtime (C), linked into every test
libvocr.a: $(VOCR_SRC) $(wildcard ../plugin/Includes/vocr/*.h)
	rm -f $@ vocr_*.o
	for f in $(VOCR_SRC); do $(CC) $(CFLAGS_VOCR) -I../plugin/Includes/vocr -c $$f -o vocr_$$(basename $$f .c).o || exit 1; done
	ar rcs $@ vocr_*.o

test_core: test_core.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_core.cpp $(CORE) $(LDLIBS)

test_net: test_net.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_net.cpp $(CORE) $(LDLIBS)

bmp_tool: bmp_tool.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ bmp_tool.cpp $(CORE) $(LDLIBS)

test_wrap: test_wrap.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_wrap.cpp $(CORE) $(LDLIBS)

test_ocr_core: test_ocr_core.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_ocr_core.cpp $(CORE) $(LDLIBS)

test_ui: test_ui.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_ui.cpp $(CORE) $(LDLIBS)

# dicts/ files against dict.bin from the same sources: make test_display; ./test_display dict.bin jitendex.ktd
test_display: test_display.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_display.cpp $(CORE) $(LDLIBS)

# pitch accent / frequency files: ./test_meta jitendex.ktd kanjium.ktm jpdb.ktm
test_meta: test_meta.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_meta.cpp $(CORE) $(LDLIBS)

# switching dictionaries: ./test_switch jitendex.ktd jmnedict.ktd
test_switch: test_switch.cpp libvocr.a $(CORE) $(wildcard ../plugin/Includes/core/*.hpp)
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_switch.cpp $(CORE) $(LDLIBS)

test_memshare: test_memshare.cpp ../plugin/Sources/core/mem_share.cpp ../plugin/Includes/core/mem_share.hpp
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_memshare.cpp ../plugin/Sources/core/mem_share.cpp

# the plugin's copy for extended-memory games: ./test_swapver [Kotoba3DS.3gx]
test_swapver: test_swapver.cpp ../plugin/Sources/core/swap_version.cpp ../plugin/Includes/core/swap_version.hpp
	$(CXX) $(CXXFLAGS) -I../plugin/Includes -o $@ test_swapver.cpp ../plugin/Sources/core/swap_version.cpp

run: test_wrap test_core test_ocr_core test_ui test_memshare test_swapver
	./test_memshare
	./test_swapver
	./test_core $(DICT)
	./test_wrap $(DICT)
	./test_ocr_core $(DICT)
	./test_ui $(DICT)

clean:
	rm -f test_swapver test_meta test_switch test_display test_memshare test_core test_net bmp_tool test_wrap test_ocr_core test_ui libvocr.a vocr_*.o

.PHONY: run clean
