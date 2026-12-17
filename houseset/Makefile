# Builds build/peeps_houses.grf, the store industries and the quarter houses.
SOURCES := $(wildcard src/*.pnml)
SHEETS := $(sort $(shell grep -ho '\.\./art/[a-z_/]*\.png' $(SOURCES)))
# The system nmlc is older and lacks the badges property, and nml 0.9.0 needs tools/nmlc_badges.py for badges on
# multi-tile houses.
NMLC ?= uvx --from nml==0.9.0 python ../tools/nmlc_badges.py
GRF := build/peeps_houses.grf

.DELETE_ON_ERROR:

$(GRF): build/peeps_houses.nml $(wildcard lang/*.lng) $(SHEETS)
	$(NMLC) -c --cache-dir=build/cache --lang-dir=lang --grf=$@ $<

build/peeps_houses.nml: $(SOURCES)
	@mkdir -p build
	cpp -nostdinc -undef -x c -o $@ src/peeps_houses.pnml

clean:
	rm -rf build

.PHONY: clean
