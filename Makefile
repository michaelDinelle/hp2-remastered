CXX = clang++
FLAGS = -std=gnu++20 -O2 -fno-strict-aliasing -fwrapv -ffp-contract=off -w -Ilib/include -Isrc -Ibuild/gen -isystem /opt/homebrew/include
GEN = $(patsubst build/gen/%.cpp,build/obj/%.o,$(wildcard build/gen/*.cpp))
SRC = $(patsubst src/%.cpp,build/obj/src_%.o,$(wildcard src/*.cpp)) $(patsubst src/%.mm,build/obj/src_%.o,$(wildcard src/*.mm))
build/chamber: $(GEN) $(SRC)
	$(CXX) $(filter-out $(addprefix build/obj/,$(notdir $(filter-out $(GEN),$(wildcard build/obj/code*.o)))),$^) -o $@ -Flib/mac -framework SDL3 -framework OpenGL -framework AppKit -framework CoreText -framework CoreGraphics -rpath $(CURDIR)/lib/mac $(addprefix /opt/homebrew/lib/,libvorbisfile.a libvorbis.a libogg.a)
gen: $(GEN)
build/obj/%.o: build/gen/%.cpp build/gen/protos.h src/cpu.h
	@mkdir -p build/obj; $(CXX) $(FLAGS) -c $< -o $@
build/obj/src_%.o: src/%.mm $(wildcard src/*.h)
	@mkdir -p build/obj; $(CXX) $(FLAGS) -fobjc-arc -c $< -o $@
build/obj/src_%.o: src/%.cpp $(wildcard src/*.h) build/gen/native.h
	@mkdir -p build/obj; $(CXX) $(FLAGS) -c $< -o $@
