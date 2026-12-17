# Builds build/peeps_industries.grf. FIRS sheets download once into build/firs, pinned to one FIRS commit, and a new pin
# clears them. src/firs/*.pnml come from tools/firs_import.py, which reads the same pin.
FIRS_COMMIT := ad15067280aeb897bca051f0eb00d9738a036ac9
FIRS_URL := https://raw.githubusercontent.com/andythenorth/firs/$(FIRS_COMMIT)/src/graphics
FIRS_PIN := build/firs/.pin-$(FIRS_COMMIT)
SOURCES := $(wildcard src/*.pnml src/firs/*.pnml)
FIRS_SHEETS := $(sort $(patsubst build/firs/%,%,$(shell grep -ho 'build/firs/[a-z_/]*\.png' $(SOURCES))))
CALM_SHEETS := $(sort $(shell grep -ho 'build/calm/[0-9]*/[a-z_/]*\.png' $(SOURCES)))
# The system nmlc is older and lacks cargo classes FIRS uses.
NMLC ?= uvx --from nml==0.9.0 nmlc
GRF := build/peeps_industries.grf

.DELETE_ON_ERROR:

$(GRF): build/peeps_industries.nml $(wildcard lang/*.lng) $(addprefix build/firs/,$(FIRS_SHEETS)) $(CALM_SHEETS) $(wildcard gfx/*.png) $(wildcard ../art/*/*_sprites.png)
	$(NMLC) -c --cache-dir=build/cache --lang-dir=lang --grf=$@ $<

build/peeps_industries.nml: $(SOURCES)
	@mkdir -p build
	cpp -nostdinc -undef -x c -o $@ src/peeps_industries.pnml
	@repeats=$$(grep -o 'item(FEAT_INDUSTRYTILES, [a-z0-9_]*, [0-9]*' $@ | sed 's/.*, //' | sort | uniq -d); \
		if [ -n "$$repeats" ]; then echo "industry tile IDs used twice: $$repeats" >&2; exit 1; fi

$(FIRS_PIN):
	rm -rf build/firs
	@mkdir -p build/firs
	touch $@

build/firs/%: $(FIRS_PIN)
	@mkdir -p $(dir $@)
	curl -sSfL -o $@ $(FIRS_URL)/$*

build/calm/35/%: build/firs/% tools/calm_sheet.py
	uv run --quiet tools/calm_sheet.py 35 $< $@

build/calm/50/%: build/firs/% tools/calm_sheet.py
	uv run --quiet tools/calm_sheet.py 50 $< $@

# Keeps the downloaded sheets only the calm copies use.
.SECONDARY:

clean:
	rm -rf build/peeps_industries.* build/cache

.PHONY: clean
