# Copied from color's Makefile, which came from security's, font's and model's.
# SUITE, PROJECT and the dependency list are what changed; color's oracle
# section and its fuzz rules are removed rather than renamed (nothing here
# parses untrusted input yet, and a gate that names nothing it checks is worse
# than absent).
#
# What this library adds to the usual set is the shape family's determinism and
# structure gates (no fused multiply-adds, no x87, no libm, and dependencies
# only on the libraries EDGES_ALLOWED names), each in TEST_GATES and each shown
# to fail by check-gates:
#
#   check-fp-contract  every compile-flag set names -ffp-contract=off
#   check-edges        #includes and NEEDED entries stay inside EDGES_ALLOWED
#   check-libm         no libm function is referenced or defined
#   check-no-x87       no x87 instruction in the objects (the i686 arm is run
#                      by suite/tools/xarch/shape.sh, which needs a cross compiler)
#   check-gates        plants a violation for each of the above and requires
#                      the gate to fail on it, and to pass its control
#
# The test-executable rules keep section 6's shape: the static archive is a
# normal prerequisite of every test because the recipe links it, and the .so
# is order-only because check-symbols wants it and the tests do not link it.

SUITE := ghoti.io
PROJECT := math

# The libraries this one depends on: the fourth field of its line in
# suite/libraries.txt. There are none. One named here is found by pkg-config
# and is a hard error when it is not.
DEPS :=

# The libraries whose headers this one may include and whose shared objects it
# may link (check-edges), as a regular expression alternation. Itself is always
# allowed. It is wider than DEPS where a dependency's own public headers
# include a further library (AD-2: transitive reach is not a manifest edge, but
# it is not a violation to include what a dependency's header already pulls in).
# No other library is allowed here; the gates want a name, so it is this one's.
EDGES_ALLOWED := $(PROJECT)

# no, for every library: nothing is exempt from check-libm (AD-22, amended
# 2026-10-18: math supplies sqrt, floor and the rest itself, so its own objects
# are judged too). Anything else fails check-gates.
LIBM_EXEMPT := no

BUILD ?= release
MAJOR_VERSION := 0
MINOR_VERSION := 0.0
VERSION_MINOR_ONLY := $(word 1,$(subst ., ,$(MINOR_VERSION)))
VERSION_PATCH_ONLY := $(or $(word 2,$(subst ., ,$(MINOR_VERSION))),0)
VERSION := $(MAJOR_VERSION).$(MINOR_VERSION)

# Names this build everywhere: the .pc file, the install directory, the soname
# and the symbol token. Defaults to the major version. Override for a build
# that wants its own identity: make BRANCH=-dev
BRANCH ?= -$(MAJOR_VERSION)

ifeq ($(BRANCH),-$(MAJOR_VERSION))
VERSION_STRING := $(VERSION)
else
VERSION_STRING := $(VERSION)$(BRANCH)
endif

# override: BRANCH may have come from the command line, and a command-line
# variable otherwise beats a plain assignment. Without it, `make BRANCH=-dev
# BUILD=debug` produced a debug build carrying the release token.
ifeq ($(BUILD),debug)
    override BRANCH := $(BRANCH)-debug
    override VERSION_STRING := $(VERSION_STRING)-debug
endif

# Decided here, before the platform rewrite below. `BUILD := linux/$(BUILD)`
# is a plain assignment, so a command-line BUILD=debug stays "debug" and an
# environment BUILD=debug becomes "linux/debug". Testing it up here is true
# in both cases. Release is -O2 because that is what ships.
ifeq ($(BUILD),debug)
OPT_CFLAGS := -O0
else
OPT_CFLAGS := -O2
endif

# The shared object records only the libraries it uses (AD-2: transitive reach
# does not count). pkg-config --libs of a dependency lists that dependency's own
# dependencies too (image brings compress and security), and without this they
# would all appear in NEEDED, where check-edges rightly refuses them.
ifeq ($(shell uname -s),Linux)
AS_NEEDED := -Wl,--as-needed
else
AS_NEEDED :=
endif

BASE_NAME := lib$(SUITE)-$(PROJECT)$(BRANCH).so
LIBVER_SYMBOL := $(shell echo "ghotiio_$(PROJECT)$(BRANCH)" | sed 's/[.-]/_/g')
BASE_NAME_PREFIX := lib$(SUITE)-$(PROJECT)$(BRANCH)
SO_NAME := $(BASE_NAME).$(MAJOR_VERSION)
STATIC_TARGET := $(BASE_NAME_PREFIX).a
ENV_VARS :=

# Do not assign PKG_CONFIG_PATH. Make exports an inherited variable with
# whatever value the makefile last gave it, so overwriting it handed every
# sub-make a different path from the parent's.
PKG_CONFIG_PATH_ENV := $(PKG_CONFIG_PATH)

UNAME_S := $(shell uname -s)

ifeq ($(UNAME_S), Linux)
	OS_NAME := Linux
	LIB_EXTENSION := so
	OS_SPECIFIC_CXX_FLAGS := -shared
	OS_SPECIFIC_LIBRARY_NAME_FLAG := -Wl,-soname,$(SO_NAME)
	TARGET := $(SO_NAME).$(MINOR_VERSION)
	EXE_EXTENSION :=
	PC_INSTALL_PATH := /usr/local/share/pkgconfig
	INCLUDE_INSTALL_PATH := /usr/local/include
	LIB_INSTALL_PATH := /usr/local/lib
	PC_INCLUDE_DIR := $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH)
	PC_LIB_DIR := $(LIB_INSTALL_PATH)/$(SUITE)
	override BUILD := linux/$(BUILD)

else ifeq ($(UNAME_S), Darwin)
	OS_NAME := Mac
	LIB_EXTENSION := dylib
	OS_SPECIFIC_CXX_FLAGS := -shared
	OS_SPECIFIC_LIBRARY_NAME_FLAG := -Wl,-install_name,$(BASE_NAME_PREFIX).dylib
	TARGET := $(BASE_NAME_PREFIX).dylib
	EXE_EXTENSION :=
	PC_INSTALL_PATH := /usr/local/share/pkgconfig
	INCLUDE_INSTALL_PATH := /usr/local/include
	LIB_INSTALL_PATH := /usr/local/lib
	PC_INCLUDE_DIR := $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH)
	PC_LIB_DIR := $(LIB_INSTALL_PATH)/$(SUITE)
	override BUILD := mac/$(BUILD)

# TODO(windows): the Windows branches in this file were adapted from color's
# and font's and have never been run for this library. suite/tools/xwin/shape.sh
# runs the cross-target hash fixture under wine, not this Makefile.
else ifeq ($(findstring MINGW32_NT,$(UNAME_S)),MINGW32_NT)
	OS_NAME := Windows
	LIB_EXTENSION := dll
	OS_SPECIFIC_CXX_FLAGS := -shared
	OS_SPECIFIC_LIBRARY_NAME_FLAG = -Wl,--out-implib,$(APP_DIR)/$(BASE_NAME_PREFIX).dll.a
	TARGET := $(BASE_NAME_PREFIX).dll
	EXE_EXTENSION := .exe
	PC_INSTALL_PATH := /mingw32/lib/pkgconfig
	INCLUDE_INSTALL_PATH := /mingw32/include
	LIB_INSTALL_PATH := /mingw32/lib
	BIN_INSTALL_PATH := /mingw32/bin
	PC_INCLUDE_DIR = $(shell cygpath -m $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH))
	PC_LIB_DIR = $(shell cygpath -m $(LIB_INSTALL_PATH)/$(SUITE))
	override BUILD := win32/$(BUILD)

else ifeq ($(findstring MINGW64_NT,$(UNAME_S)),MINGW64_NT)
	OS_NAME := Windows
	LIB_EXTENSION := dll
	OS_SPECIFIC_CXX_FLAGS := -shared
	OS_SPECIFIC_LIBRARY_NAME_FLAG = -Wl,--out-implib,$(APP_DIR)/$(BASE_NAME_PREFIX).dll.a
	TARGET := $(BASE_NAME_PREFIX).dll
	EXE_EXTENSION := .exe
	PC_INSTALL_PATH := /mingw64/lib/pkgconfig
	INCLUDE_INSTALL_PATH := /mingw64/include
	LIB_INSTALL_PATH := /mingw64/lib
	BIN_INSTALL_PATH := /mingw64/bin
	PC_INCLUDE_DIR = $(shell cygpath -m $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH))
	PC_LIB_DIR = $(shell cygpath -m $(LIB_INSTALL_PATH)/$(SUITE))
	override BUILD := win64/$(BUILD)

else
    $(error Unsupported OS: $(UNAME_S))
endif

ifdef PREFIX
INCLUDE_INSTALL_PATH := $(PREFIX)/include
LIB_INSTALL_PATH := $(PREFIX)/lib
BIN_INSTALL_PATH := $(PREFIX)/bin
PC_INSTALL_PATH := $(PREFIX)/share/pkgconfig
ifeq ($(OS_NAME), Windows)
PC_INCLUDE_DIR = $(shell cygpath -m $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH))
PC_LIB_DIR = $(shell cygpath -m $(LIB_INSTALL_PATH)/$(SUITE))
else
PC_INCLUDE_DIR := $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH)
PC_LIB_DIR := $(LIB_INSTALL_PATH)/$(SUITE)
endif
LDCONF_INSTALL_PATH :=
endif

PKG_CONFIG_LOOKUP_PATH := $(if $(PKG_CONFIG_PATH_ENV),$(PKG_CONFIG_PATH_ENV):)$(PC_INSTALL_PATH)

CC := cc

# AD-17 and AD-26: on 32-bit x86 a double is computed in SSE, not in the x87
# stack, whose 80-bit registers round a sum twice. The compiler is asked what it
# builds for, not the machine it runs on: a cross compiler and `CC="gcc -m32"`
# on a 64-bit host need the flags too (tools/check-arch-flags.sh).
ARCH_FP_FLAGS := $(if $(shell $(CC) $(EXTRA_CFLAGS) -dM -E -x c /dev/null 2>/dev/null | grep -w __i386__),-msse2 -mfpmath=sse)

# -ffp-contract=off is named, not inherited (CONVENTIONS section 6): a fused
# multiply-add rounds once where the reference rounds twice. GCC contracts by
# default only in the GNU modes and clang's default is "on". Every set below
# that names a -std carries it, and tools/check-fp-contract.sh fails when one
# does not, the sanitizer sets included. A fuzz build added later needs its
# own FUZZ_CFLAGS and FUZZ_CXXFLAGS naming it, which the gate will then read.
CXX := g++
CXXFLAGS := -pedantic-errors -Wall -Wextra -Werror -Wno-error=unused-function -Wfatal-errors -std=c++20 -O1 -g -ffp-contract=off $(ARCH_FP_FLAGS) $(EXTRA_CXXFLAGS)
# -Wstrict-aliasing=1 and -fstrict-aliasing, named rather than inherited.
# -Wall sets the aliasing warning to level 3, which is silent on the probe
# check-aliasing compiles. An explicit level beats -Wall from either side.
# -fstrict-aliasing is off below -O2 unless named, so a debug or coverage
# tree would otherwise have the warning armed and the assumption off.
# The probe is a pointer parameter stored through a second variable: that
# shape is reported at level 1 and silent at 0, 2, and 3. Do not simplify it
# to `*(int *)&local`, which fires at every level from 1 up and certifies
# nothing. check-aliasing is the measurement.
CFLAGS := -pedantic-errors -Wall -Wextra -Werror -Wfloat-conversion -fstrict-aliasing -Wstrict-aliasing=1 -Wno-error=unused-function -Wfatal-errors -std=c17 $(OPT_CFLAGS) -ffp-contract=off -fno-math-errno $(ARCH_FP_FLAGS) -g $(EXTRA_CFLAGS)
ifeq ($(OS_NAME), Windows)
CFLAGS += -DGMATH_STATIC
CXXFLAGS += -DGMATH_STATIC
endif
LIB_CFLAGS := $(CFLAGS) -fvisibility=hidden -DGMATH_BUILD $(EXTRA_CFLAGS)
# For a gate that builds one source file with a defect in it: without the second copy of
# exp, log, pow and tan (src/elementary/fused_choice.h), which would hide the defect.
PLANT_LIB_CFLAGS := $(LIB_CFLAGS) -DGMATH_NO_FUSED_CHOICE
# C++ callers must see the library query backend selected through C flags.
override CXXFLAGS += $(filter -DGMATH_NEARBY_FENV_QUERY%,$(LIB_CFLAGS))
# The production library and examples are C and must not inherit host libm
# or a C++ runtime. Host-reference/fenv test programs name their own support.
LDFLAGS := $(EXTRA_LDFLAGS)
TEST_PLATFORM_LIBS := -lm
TEST_LINK_FLAGS = $(LDFLAGS) $(TEST_PLATFORM_LIBS)
ifdef PREFIX
LDFLAGS += -Wl,-rpath,$(LIB_INSTALL_PATH)/$(SUITE)
ifeq ($(OS_NAME), Windows)
export PATH := $(BIN_INSTALL_PATH):$(PATH)
endif
endif

BUILD_DIR := ./build/$(BUILD)
OBJ_DIR := $(BUILD_DIR)/objects
FLAGS_STAMP := $(OBJ_DIR)/.flags
GEN_DIR := $(BUILD_DIR)/generated
APP_DIR := $(BUILD_DIR)/apps

ifeq ($(UNAME_S), Linux)
	LIB_CFLAGS += -fPIC
endif

INCLUDE := -I include/ -I $(GEN_DIR)/

# libver-gen is here so that suite/tools/xarch/shape.sh can write the generated
# header for a cross build without any dependency installed.
DEPLESS_GOALS := check-target-contracts prepare-long-double-dd-corpus docs docs-pdf clean fuzz-clean cloc help libver-gen prepare-corpora prepare-atan-corpus prepare-grid-corpora prepare-long-double-nine-corpus clean-long-double-nine-corpus prepare-long-double-eleven-corpus clean-long-double-eleven-corpus prepare-long-double-seventeen-corpus check-long-double-seventeen-oracle check-error-gamma-oracle validate-long-double-seventeen-host
ifeq ($(filter-out $(DEPLESS_GOALS),$(or $(MAKECMDGOALS),all)),)
SKIP_DEP_CHECK := 1
endif

# The names carry $(BRANCH), as the installed files do.
DEP_PCS := $(foreach d,$(DEPS),ghoti.io-$(d)$(BRANCH))
$(foreach pc,$(DEP_PCS),$(if $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --exists $(pc) 2>/dev/null && echo yes),,$(if $(SKIP_DEP_CHECK),,$(error $(pc) was not found by pkg-config. Build and install it into a prefix (install.sh in the suite repository, github.com/Ghoti-io/suite, builds every library in order) and pass the same PREFIX here - or point PKG_CONFIG_PATH at the directory holding its .pc file. There is deliberately no sibling-checkout fallback.))))
DEP_CFLAGS := $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --cflags $(DEP_PCS) 2>/dev/null)
DEP_LIBS := $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --libs $(DEP_PCS) 2>/dev/null)
INCLUDE += $(DEP_CFLAGS)

SOURCES := $(shell find src -type f -name '*.c')
LIBOBJECTS := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(SOURCES))

TESTFLAGS := `PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --libs --cflags gtest`

# coverage clears this: --coverage links the gcov runtime, whose mangle_path
# check-symbols is right to reject in a shipping library.
PRODUCTION_LINK_GATE := $(if $(filter Linux,$(OS_NAME)),check-production-link)
X87_ROUNDING_GATE := $(if $(filter Linux,$(OS_NAME)),check-x87-rounding)
TEST_GATES ?= check-arch-flags check-rounding-mode check-decimal-table check-product check-four-force-flags check-long-double-dd check-long-double-dd-controls check-strict-build check-long-double-seventeen check-long-double-seventeen-controls check-long-double-eleven check-long-double-eleven-controls check-long-double-nine check-long-double-nine-controls check-long-double-scale check-long-double-scale-controls check-long-double check-long-double-controls check-symbols check-remaining check-error-gamma check-inverse-hyperbolic check-hyperbolic check-log1p-expm1 check-inverse-trig check-grid-cache $(X87_ROUNDING_GATE) $(PRODUCTION_LINK_GATE) check-atan-cache check-atan-bench-controls check-atan-oracle-controls check-atan-controls check-atan-harness check-planted-atan check-atan check-atan-oracle check-positive-difference-bench-controls check-positive-difference-oracle-controls check-positive-difference check-positive-difference-harness check-positive-difference-controls check-planted-positive-difference check-positive-difference-oracle check-currentint-baseline-controls check-currentint-bench-controls check-currentint-link check-currentint-controls check-currentint check-planted-currentint check-currentint-oracle check-currentint-oracle-controls check-nearby-mode-plants check-nearby-link check-nearby check-planted-nearby check-nearby-controls check-nearby-oracle check-nearby-oracle-controls check-ieee-remainder-prior-driver check-ieee-remainder-portable check-ieee-remainder check-planted-ieee-remainder check-ieee-remainder-reference-controls check-ieee-remainder-oracle check-cbrtf-fast-budget check-cbrtf-compat-driver check-cbrtf check-planted-cbrtf check-cbrtf-oracle check-long-scale check-planted-long-scale check-long-scale-oracle check-exponent-domain-driver check-exponent-value check-planted-exponent-value check-exponent-value-oracle check-fraction-split-oracle check-fraction-split check-planted-fraction-split check-aliasing check-stamps check-fp-contract check-edges check-libm check-no-x87 check-gates check-corpus-hash check-trig-bounds check-planted check-oracle-fresh check-remainder-corpus check-bigint-corpus check-planted-bigint check-bigint-subquadratic check-radix-corpus check-number-corpus check-number-locale check-planted-numbers check-extrema-corpus check-logbase-oracle check-exp2-oracle check-exp2f-oracle check-exp2f-special check-expf-oracle check-expf-special check-logf-oracle check-logf-special check-log10f-oracle check-log10f-special check-hypotf-oracle check-hypotf-special check-atan2f-oracle check-atan2f-special check-budget-optimization check-adjacent-oracle check-adjacent-special check-planted-adjacent check-adjacent-compat-driver check-floatscale-oracle check-floatscale-special check-planted-floatscale check-intround-oracle check-intround-special check-planted-intround check-planted-atanf check-atanf-special check-atanf-compat check-atanf-oracle check-cbrt-oracle check-floatbasic-oracle check-floatbasic-special check-floattrig-oracle check-floattrig-special check-floattrig-wide run-examples check-sanitizer-build

VALGRIND_FLAGS := --leak-check=full --show-leak-kinds=definite,indirect,possible --track-origins=yes --error-exitcode=1 --suppressions=tests/valgrind.supp

TEST_HELPER_SRC := $(wildcard tests/test_helpers.cpp)
TEST_HELPER_OBJ := $(patsubst tests/%.cpp,$(OBJ_DIR)/tests/%.o,$(TEST_HELPER_SRC))

# The archive, not the shared library: a static link resolves hidden symbols.
# --whole-archive because a constructor-registered object would otherwise be
# dropped. The archive is a normal prerequisite of every test, so a clean
# tree builds it; the .so is order-only because check-symbols wants it and
# the tests do not link it.
SELF_LIBRARY := -Wl,--whole-archive $(APP_DIR)/$(STATIC_TARGET) -Wl,--no-whole-archive $(DEP_LIBS)

ifeq ($(OS_NAME), Windows)
# MinGW's fesetenv leaves the SSE control register as the test set it; the
# test programs link their own ahead of it (tests/windows_fenv.c).
TEST_FENV_OBJ := $(OBJ_DIR)/tests/windows_fenv.o
TEST_LDFLAGS := -Wl,--wrap=__mingw_fprintf $(TEST_FENV_OBJ)
else
TEST_FENV_OBJ :=
TEST_LDFLAGS :=
endif

TEST_PAIRS := $(shell find tests -type f -name 'test_*.cpp' 2>/dev/null | sort | grep -v test_helpers | while read f; do \
	echo "$$f|$$(basename "$$f" .cpp | sed 's/test_/test/; s/^test\([a-z]\)/test\U\1/')"; done)
TEST_SOURCES := $(foreach pair,$(TEST_PAIRS),$(word 1,$(subst |, ,$(pair))))
TEST_NAMES := $(foreach pair,$(TEST_PAIRS),$(word 2,$(subst |, ,$(pair))))
TEST_EXECUTABLES := $(addprefix $(APP_DIR)/,$(addsuffix $(EXE_EXTENSION),$(TEST_NAMES)))

EXAMPLE_SOURCES := $(shell find examples -type f -name '*.c' 2>/dev/null)
EXAMPLES := $(patsubst examples/%.c,$(APP_DIR)/examples/%$(EXE_EXTENSION),$(EXAMPLE_SOURCES))

all: $(APP_DIR)/$(TARGET) $(APP_DIR)/$(STATIC_TARGET) ## Build shared + static libraries

TEST_DEPFILES := $(foreach pair,$(TEST_PAIRS),$(OBJ_DIR)/tests/$(basename $(notdir $(word 1,$(subst |, ,$(pair))))).d)
DEPFILES := $(LIBOBJECTS:.o=.d) $(TEST_HELPER_OBJ:.o=.d) $(TEST_DEPFILES)
-include $(DEPFILES)

LIBVER_GEN := $(GEN_DIR)/ghoti.io/$(PROJECT)/libver_gen.h

.PHONY: force-libver
force-libver:

$(LIBVER_GEN): force-libver
	@if [ -z "$(LIBVER_SYMBOL)" ]; then \
		printf "### LIBVER_SYMBOL is empty ###\n" >&2; \
		printf "Every exported symbol would lose its version namespace.\n" >&2; \
		exit 1; \
	fi
	@mkdir -p $(@D)
	@printf '%s\n' \
		'// Generated by the Makefile. Do not edit.' \
		'#ifndef GHOTI_IO_GMATH_LIBVER_GEN_H' \
		'#define GHOTI_IO_GMATH_LIBVER_GEN_H' \
		'' \
		'/** The symbol namespace for this build, from the Makefile'"'"'s BRANCH. */' \
		'#define GHOTIIO_MATH_NAME $(LIBVER_SYMBOL)' \
		'' \
		'/** Human-readable version of this build. */' \
		'#define GHOTIIO_MATH_VERSION "$(VERSION_STRING)"' \
		'' \
		'/** The same version as three integers. */' \
		'#define GHOTIIO_MATH_VERSION_MAJOR $(MAJOR_VERSION)' \
		'#define GHOTIIO_MATH_VERSION_MINOR $(VERSION_MINOR_ONLY)' \
		'#define GHOTIIO_MATH_VERSION_PATCH $(VERSION_PATCH_ONLY)' \
		'' \
		'#endif // GHOTI_IO_GMATH_LIBVER_GEN_H' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

libver-gen: $(LIBVER_GEN) ## Write the generated version header (needs no dependency)

$(OBJ_DIR)/%.o: src/%.c $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(LIB_CFLAGS) $(INCLUDE) -c $< -MMD -MP -MF $(@:.o=.d) -o $@

$(APP_DIR)/$(TARGET): $(LIBOBJECTS)
	@mkdir -p $(@D)
	$(CC) $(LIB_CFLAGS) -shared -o $@ $^ $(LDFLAGS) $(AS_NEEDED) $(DEP_LIBS) $(OS_SPECIFIC_LIBRARY_NAME_FLAG)
ifeq ($(OS_NAME), Linux)
	@ln -f -s $(TARGET) $(APP_DIR)/$(SO_NAME)
	@ln -f -s $(SO_NAME) $(APP_DIR)/$(BASE_NAME)
endif

$(APP_DIR)/$(STATIC_TARGET): $(LIBOBJECTS)
	@mkdir -p $(@D)
	@rm -f $@
	ar rcs $@ $^

ifneq ($(TEST_HELPER_SRC),)
$(TEST_HELPER_OBJ): $(TEST_HELPER_SRC) $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -MMD -MP -MF $(@:.o=.d) -o $@
endif

$(OBJ_DIR)/tests/%.o: tests/%.cpp $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -Itests -c $< -MMD -MP -MF $(@:.o=.d) -o $@

$(OBJ_DIR)/tests/%.o: tests/unit/%.cpp $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -Itests -c $< -MMD -MP -MF $(@:.o=.d) -o $@

$(OBJ_DIR)/tests/windows_fenv.o: tests/windows_fenv.c $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

define test-executable-rule
TEST_OBJ_$1 := $(OBJ_DIR)/tests/$(basename $(notdir $1)).o

$(APP_DIR)/$2$(EXE_EXTENSION): $$(TEST_OBJ_$1) $(TEST_HELPER_OBJ) $(TEST_FENV_OBJ) \
		$(APP_DIR)/$(STATIC_TARGET) | $(APP_DIR)/$(TARGET)
	@mkdir -p $$(@D)
	$(CXX) $(CXXFLAGS) -o $$@ $$(TEST_OBJ_$1) $(TEST_HELPER_OBJ) $(TEST_LINK_FLAGS) $(TEST_LDFLAGS) $(SELF_LIBRARY) $(DEP_LIBS) $(TESTFLAGS)
endef

$(foreach pair,$(TEST_PAIRS),\
	$(eval $(call test-executable-rule,$(word 1,$(subst |, ,$(pair))),$(word 2,$(subst |, ,$(pair))))))

$(APP_DIR)/examples/%$(EXE_EXTENSION): examples/%.c $(APP_DIR)/$(STATIC_TARGET) \
		$(FLAGS_STAMP) | $(APP_DIR)/$(TARGET) $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(LDFLAGS) $(SELF_LIBRARY) $(DEP_LIBS)

.PHONY: clean cloc docs docs-pdf examples coverage check-symbols check-stamps check-aliasing
.PHONY: run-examples
.PHONY: check-fp-contract check-edges check-libm check-no-x87 check-gates libver-gen
.PHONY: oracle-selfcheck bench check-corpus-hash check-planted check-planted-exact check-planted-decimal check-oracle-fresh oracle-build oracle-version oracle-fit oracle-corpus oracle-fresh corpus-hash-update
.PHONY: check-planted-remainder check-remainder-corpus check-bigint-corpus check-radix-corpus check-planted-bigint check-bigint-subquadratic bench-bigint
.PHONY: check-number-corpus check-number-locale check-planted-numbers
.PHONY: check-planted-extrema check-extrema-corpus
.PHONY: check-planted-logbase check-logbase-oracle oracle-logbase oracle-fit-logbase
.PHONY: check-planted-exp2 check-exp2-oracle oracle-exp2
.PHONY: check-planted-exp2f check-exp2f-oracle oracle-exp2f
.PHONY: check-planted-expf check-expf-oracle oracle-expf
.PHONY: check-planted-logf check-logf-oracle oracle-logf
.PHONY: check-planted-log10f check-log10f-oracle oracle-log10f
.PHONY: check-planted-hypotf check-hypotf-oracle oracle-hypotf
.PHONY: check-planted-atan2f check-atan2f-oracle oracle-atan2f
.PHONY: check-planted-cbrt check-cbrt-oracle oracle-cbrt oracle-fit-cbrt
.PHONY: check-planted-floattrig check-floattrig-oracle oracle-floattrig check-floattrig-special
.PHONY: check-planted-floatbasic check-floatbasic-oracle oracle-floatbasic check-floatbasic-special
.PHONY: all install test test-quiet test-asan test-valgrind test-valgrind-quiet test-watch uninstall watch check-sanitizer-build
.PHONY: all-debug install-debug test-debug test-valgrind-debug test-watch-debug uninstall-debug watch-debug
.PHONY: fuzz fuzz-clean

watch: ## Watch sources and rebuild
	@while true; do \
		make --no-print-directory all; \
		inotifywait -qr -e modify -e create -e delete -e move src include tests Makefile; \
		done

test-watch: ## Watch sources and rerun the tests
	@while true; do \
		make --no-print-directory test; \
		inotifywait -qr -e modify -e create -e delete -e move src include tests Makefile; \
		done

examples: $(APP_DIR)/$(TARGET) $(EXAMPLES) ## Build the examples

# Every example is run, not only compiled (story 16): one that is only compiled rots unseen, its calls still linking
# while what it claims stops being true. Each example checks what it shows and exits non-zero when that does not
# hold; tools/run-examples.sh first shows itself failing on planted examples, then runs these. A target that runs a
# built program sets LD_LIBRARY_PATH (CONVENTIONS section 6).
run-examples: $(EXAMPLES) ## Build and run every example; fail on one that exits non-zero
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" sh tools/run-examples.sh $(BUILD_DIR)/examples-out $(EXAMPLES)

# The dependencies' library directories, from the -L words pkg-config gave, so
# a test run finds them when they are installed in a prefix of their own.
EMPTY :=
SPACE := $(EMPTY) $(EMPTY)
DEP_LIB_DIRS := $(subst $(SPACE),:,$(strip $(patsubst -L%,%,$(filter -L%,$(DEP_LIBS)))))
TEST_LD_PATH := $(APP_DIR):$(LIB_INSTALL_PATH)/$(SUITE)$(if $(DEP_LIB_DIRS),:$(DEP_LIB_DIRS))

check-aliasing: ## Fail if -Wstrict-aliasing is not armed at level 1
	@mkdir -p $(BUILD_DIR)
	@printf 'int gmath_alias_probe(float * f);\nint gmath_alias_probe(float * f) { int * i = (int *)f; *i = 7; return *i; }\n' > $(BUILD_DIR)/alias_probe.c
	@printf 'int gmath_alias_clean(int * i);\nint gmath_alias_clean(int * i) { *i = 7; return *i; }\n' > $(BUILD_DIR)/alias_clean.c
	@probe=$$($(CC) $(CFLAGS) -Wno-error -c $(BUILD_DIR)/alias_probe.c -o $(BUILD_DIR)/alias_probe.o 2>&1); \
	ctl=$$($(CC) $(CFLAGS) -Wno-error -c $(BUILD_DIR)/alias_clean.c -o $(BUILD_DIR)/alias_clean.o 2>&1); ctlrc=$$?; \
	if [ $$ctlrc -ne 0 ]; then \
		printf 'check-aliasing: the control file did not compile, so this gate is measuring nothing:\n%s\n' "$$ctl" >&2; \
		exit 1; \
	fi; \
	if printf '%s' "$$ctl" | grep -q 'strict-aliasing'; then \
		printf 'check-aliasing: the control file drew a strict-aliasing diagnostic, so the probe proves nothing:\n%s\n' "$$ctl" >&2; \
		exit 1; \
	fi; \
	if printf '%s' "$$probe" | grep -q 'strict-aliasing'; then \
		printf 'check-aliasing: the planted violation is reported\n'; \
		exit 0; \
	fi; \
	qout=$$($(CC) -Q --help=warnings $(CFLAGS) 2>/dev/null); qrc=$$?; \
	level=$$(printf '%s' "$$qout" | awk '/-Wstrict-aliasing=</{print $$2}'); \
	if [ $$qrc -ne 0 ] || [ -z "$$level" ]; then \
		printf 'check-aliasing: no diagnostic, and %s reports no -Wstrict-aliasing level. That is a compiler which accepts the option and implements nothing.\n' "$(CC)" >&2; \
	elif [ "$$level" = 1 ]; then \
		printf 'check-aliasing: level 1 is set and the planted store still drew no diagnostic.\n' >&2; \
	else \
		printf 'check-aliasing: CFLAGS resolves to -Wstrict-aliasing=%s; only level 1 reports this probe.\n' "$$level" >&2; \
	fi; \
	exit 1

check-stamps: ## Fail if a compile rule names no flags stamp, or a stamp omits a variable
	@python3 tools/check-stamps.py

####################################################################
# The shape family's gates (AD-2, AD-17, AD-22). tools/check-gates.sh
# plants a violation for each and requires the gate to fail on it.
####################################################################

check-fp-contract: ## Fail if a compile-flag set lacks -ffp-contract=off (a fused multiply-add changes bits)
	@tools/check-fp-contract.sh

check-edges: $(APP_DIR)/$(TARGET) ## Fail on an #include or NEEDED edge outside EDGES_ALLOWED (AD-2)
	@tools/check-edges.sh --allowed '$(EDGES_ALLOWED)' --self $(PROJECT) --includes .
	@tools/check-edges.sh --allowed '$(EDGES_ALLOWED)' --self $(PROJECT) --links $(APP_DIR)

check-libm: $(APP_DIR)/$(TARGET) $(APP_DIR)/$(STATIC_TARGET) ## Fail if any libm function is referenced or defined (AD-22)
	@tools/check-libm.sh $(APP_DIR)/$(TARGET) $(APP_DIR)/$(STATIC_TARGET)

check-no-x87: $(APP_DIR)/$(STATIC_TARGET) ## Fail if an x86 object holds an x87 instruction (AD-17)
	@python3 tools/check-long-double-abi.py --archive $(APP_DIR)/$(STATIC_TARGET) --source-root src

.PHONY: check-arch-flags print-arch-fp-flags
print-arch-fp-flags:
	@echo '$(ARCH_FP_FLAGS)'

check-arch-flags: ## Fail unless the SSE flags follow the compiler's target, not the build machine
	@CC='$(CC)' EXTRA_CFLAGS='$(EXTRA_CFLAGS)' MAKE='$(MAKE_COMMAND)' tools/check-arch-flags.sh

check-gates: ## Prove each gate fails on its planted violation and passes its control
	@CC='$(CC)' GATE_PROJECT='$(PROJECT)' GATE_ALLOWED='$(EDGES_ALLOWED)' GATE_LIBM_EXEMPT='$(LIBM_EXEMPT)' tools/check-gates.sh

####################################################################
# sin, cos and tan against the multiple-precision oracle (CAP-1, AD-22)
####################################################################
#
# tests/corpus holds the oracle's committed answers (MPFR, in the pinned image
# tools/oracle/containers/mpfr); testTrig checks every result against them and
# needs no container. The container is needed to regenerate the corpus and the
# tables, and for the fresh sample below.
#
#   check-corpus-hash  the hash of the library's results over the corpus is the
#                      committed one (tests/corpus/trig.hash). The same program
#                      is built for every other target by suite/tools/xarch and
#                      xwin, which is what makes the hash a cross-target check.
#   check-trig-bounds  the closest a double comes to a multiple of pi/2, and the
#                      small arguments closest to a midpoint, by exact arithmetic
#                      (what trig.c sizes its precision by).
#   check-planted      a wrong table entry, a skipped reduction branch and
#                      the other defects in tools/check-planted.py are each
#                      built into a copy of the library and must fail the test
#                      named with them; the unplanted copy must pass.
#   check-oracle-fresh a sample drawn now, in the container, checked by testTrig.
#                      Without the container it prints SKIPPED and passes;
#                      GHOTI_ORACLE_REQUIRED=1 makes that a failure.

CORPUS_DIR := tests/corpus
HASH_PROBE := $(APP_DIR)/tools/corpus-hash$(EXE_EXTENSION)
ORACLE := python3 tools/oracle/oracle.py
ORACLE_SEED := 20261017
BENCH_REPEATS ?= 20
PLANT_JOBS ?= 4
# TESTFLAGS is a backtick expression for the shell; the planted-defect script
# splits its flags itself and needs them expanded.
GTEST_FLAGS := $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --libs --cflags gtest 2>/dev/null)

$(HASH_PROBE): tools/corpus-hash.c tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) \
		$(FLAGS_STAMP) | $(APP_DIR)/$(TARGET) $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

BENCH_PROBE := $(APP_DIR)/tools/bench-trig$(EXE_EXTENSION)
BENCH_PROBE_ELEM := $(APP_DIR)/tools/bench-elementary$(EXE_EXTENSION)
BENCH_PROBE_REMAINDER := $(APP_DIR)/tools/bench-remainder$(EXE_EXTENSION)
BENCH_PROBE_EXTREMA := $(APP_DIR)/tools/bench-extrema$(EXE_EXTENSION)
BENCH_PROBE_LOGBASE := $(APP_DIR)/tools/bench-logbase$(EXE_EXTENSION)
BENCH_PROBE_EXP2 := $(APP_DIR)/tools/bench-exp2$(EXE_EXTENSION)
BENCH_PROBE_CBRT := $(APP_DIR)/tools/bench-cbrt$(EXE_EXTENSION)
BENCH_PROBE_DECIMAL := $(APP_DIR)/tools/bench-decimal$(EXE_EXTENSION)
BENCH_PROBE_BIGINT := $(APP_DIR)/tools/bench-bigint$(EXE_EXTENSION)
BENCH_PROBE_FLOATBASIC := $(APP_DIR)/tools/bench-floatbasic$(EXE_EXTENSION)
BENCH_PROBE_FLOATTRIG := $(APP_DIR)/tools/bench-floattrig$(EXE_EXTENSION)
FLOATTRIG_SPECIAL_PROBE := $(APP_DIR)/tools/probe-floattrig-special$(EXE_EXTENSION)

$(BENCH_PROBE_FLOATTRIG): tools/bench-floattrig.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(FLOATTRIG_SPECIAL_PROBE): tools/probe-floattrig-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

check-floattrig-special: $(FLOATTRIG_SPECIAL_PROBE) ## Check raw binary32 trig special values and floating state
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(FLOATTRIG_SPECIAL_PROBE)

BENCH_PROBE_EXP2F := $(APP_DIR)/tools/bench-exp2f$(EXE_EXTENSION)
EXP2F_SPECIAL_PROBE := $(APP_DIR)/tools/probe-exp2f-special$(EXE_EXTENSION)
$(BENCH_PROBE_EXP2F): tools/bench-exp2f.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(EXP2F_SPECIAL_PROBE): tools/probe-exp2f-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

.PHONY: check-exp2f-special
check-exp2f-special: $(EXP2F_SPECIAL_PROBE) tests/corpus/exp2f-special.hash
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(EXP2F_SPECIAL_PROBE) > $(BUILD_DIR)/exp2f-special.actual && \
	 cmp tests/corpus/exp2f-special.hash $(BUILD_DIR)/exp2f-special.actual && \
	 cat $(BUILD_DIR)/exp2f-special.actual

BENCH_PROBE_EXPF := $(APP_DIR)/tools/bench-expf$(EXE_EXTENSION)
EXPF_SPECIAL_PROBE := $(APP_DIR)/tools/probe-expf-special$(EXE_EXTENSION)
$(BENCH_PROBE_EXPF): tools/bench-expf.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(EXPF_SPECIAL_PROBE): tools/probe-expf-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

.PHONY: check-expf-special
check-expf-special: $(EXPF_SPECIAL_PROBE) tests/corpus/expf-special.hash
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(EXPF_SPECIAL_PROBE) > $(BUILD_DIR)/expf-special.actual && \
	 cmp tests/corpus/expf-special.hash $(BUILD_DIR)/expf-special.actual && \
	 cat $(BUILD_DIR)/expf-special.actual

BENCH_PROBE_LOGF := $(APP_DIR)/tools/bench-logf$(EXE_EXTENSION)
LOGF_SPECIAL_PROBE := $(APP_DIR)/tools/probe-logf-special$(EXE_EXTENSION)
$(BENCH_PROBE_LOGF): tools/bench-logf.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(LOGF_SPECIAL_PROBE): tools/probe-logf-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

.PHONY: check-logf-special
check-logf-special: $(LOGF_SPECIAL_PROBE) tests/corpus/logf-special.hash
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(LOGF_SPECIAL_PROBE) > $(BUILD_DIR)/logf-special.actual && \
	 cmp tests/corpus/logf-special.hash $(BUILD_DIR)/logf-special.actual && \
	 cat $(BUILD_DIR)/logf-special.actual

BENCH_PROBE_LOG10F := $(APP_DIR)/tools/bench-log10f$(EXE_EXTENSION)
LOG10F_SPECIAL_PROBE := $(APP_DIR)/tools/probe-log10f-special$(EXE_EXTENSION)
$(BENCH_PROBE_LOG10F): tools/bench-log10f.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(LOG10F_SPECIAL_PROBE): tools/probe-log10f-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

.PHONY: check-log10f-special
check-log10f-special: $(LOG10F_SPECIAL_PROBE) tests/corpus/log10f-special.hash
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(LOG10F_SPECIAL_PROBE) > $(BUILD_DIR)/log10f-special.actual && \
	 cmp tests/corpus/log10f-special.hash $(BUILD_DIR)/log10f-special.actual && \
	 cat $(BUILD_DIR)/log10f-special.actual

BENCH_PROBE_HYPOTF := $(APP_DIR)/tools/bench-hypotf$(EXE_EXTENSION)
HYPOTF_SPECIAL_PROBE := $(APP_DIR)/tools/probe-hypotf-special$(EXE_EXTENSION)
$(BENCH_PROBE_HYPOTF): tools/bench-hypotf.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(HYPOTF_SPECIAL_PROBE): tools/probe-hypotf-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

.PHONY: check-hypotf-special
check-hypotf-special: $(HYPOTF_SPECIAL_PROBE) tests/corpus/hypotf-special.hash
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(HYPOTF_SPECIAL_PROBE) > $(BUILD_DIR)/hypotf-special.actual && \
	 cmp tests/corpus/hypotf-special.hash $(BUILD_DIR)/hypotf-special.actual && \
	 cat $(BUILD_DIR)/hypotf-special.actual

# Actual-prior tools are explicit: ordinary source builds need no Git history.
ADJACENT_REFERENCE_OBJECT ?=
ADJACENT_REFERENCE_METADATA ?= $(if $(strip $(ADJACENT_REFERENCE_OBJECT)),$(ADJACENT_REFERENCE_OBJECT).json)
.PHONY: adjacent-reference-force
adjacent-reference-force:
ADJACENT_COMPARE := $(APP_DIR)/tools/compare-adjacent$(EXE_EXTENSION)
ADJACENT_REFERENCE_PROBE := $(APP_DIR)/tools/probe-adjacent-prior$(EXE_EXTENSION)
ADJACENT_REFERENCE_BENCH := $(APP_DIR)/tools/bench-adjacent-prior$(EXE_EXTENSION)
$(ADJACENT_COMPARE): tools/compare-adjacent.c $(APP_DIR)/$(STATIC_TARGET) $(ADJACENT_REFERENCE_OBJECT) $(FLAGS_STAMP) adjacent-reference-force $(ADJACENT_REFERENCE_METADATA) tools/adjacent_baseline.py
	@test -n "$(ADJACENT_REFERENCE_OBJECT)" || { echo 'compare-adjacent requires ADJACENT_REFERENCE_OBJECT from an actual prior build' >&2; exit 1; }
	@mkdir -p $(@D)
	@python3 tools/adjacent_baseline.py "$(ADJACENT_REFERENCE_OBJECT)" "$(ADJACENT_REFERENCE_METADATA)" --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_NEXTAFTER_REFERENCE=gmath_adjacent_prior_nextafter -DGMATH_NEXTAFTERF_REFERENCE=gmath_adjacent_prior_nextafterf -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(ADJACENT_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
$(ADJACENT_REFERENCE_PROBE): tools/probe-adjacent.c tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(ADJACENT_REFERENCE_OBJECT) $(FLAGS_STAMP) adjacent-reference-force $(ADJACENT_REFERENCE_METADATA) tools/adjacent_baseline.py
	@test -n "$(ADJACENT_REFERENCE_OBJECT)" || { echo 'probe-adjacent-prior requires ADJACENT_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(@D)
	@python3 tools/adjacent_baseline.py "$(ADJACENT_REFERENCE_OBJECT)" "$(ADJACENT_REFERENCE_METADATA)" --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_NEXTAFTER_REFERENCE=gmath_adjacent_prior_nextafter -DGMATH_NEXTAFTERF_REFERENCE=gmath_adjacent_prior_nextafterf -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(ADJACENT_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
$(ADJACENT_REFERENCE_BENCH): tools/bench-adjacent.c $(APP_DIR)/$(STATIC_TARGET) $(ADJACENT_REFERENCE_OBJECT) $(FLAGS_STAMP) adjacent-reference-force $(ADJACENT_REFERENCE_METADATA) tools/adjacent_baseline.py
	@test -n "$(ADJACENT_REFERENCE_OBJECT)" || { echo 'bench-adjacent-prior requires ADJACENT_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(@D)
	@python3 tools/adjacent_baseline.py "$(ADJACENT_REFERENCE_OBJECT)" "$(ADJACENT_REFERENCE_METADATA)" --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_NEXTAFTER_BASELINE=gmath_adjacent_prior_nextafter -DGMATH_NEXTAFTERF_BASELINE=gmath_adjacent_prior_nextafterf -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(ADJACENT_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
.PHONY: check-adjacent-compat-driver check-adjacent-compat bench-adjacent-prior check-adjacent-native-controls
check-adjacent-compat-driver:
	@python3 tools/check-adjacent-compat.py --calibrate
check-adjacent-native-controls: $(APP_DIR)/$(STATIC_TARGET) $(ADJACENT_REFERENCE_OBJECT) $(ADJACENT_REFERENCE_METADATA)
	@test -n "$(ADJACENT_REFERENCE_OBJECT)" || { echo 'native controls require ADJACENT_REFERENCE_OBJECT' >&2; exit 1; }
	@NATIVE_CC='$(CC)' NATIVE_CFLAGS='$(CFLAGS) $(INCLUDE)' NATIVE_LIB_CFLAGS='$(LIB_CFLAGS) $(INCLUDE)' \
	 NATIVE_LDFLAGS='$(TEST_LINK_FLAGS)' NATIVE_LIBRARY='$(APP_DIR)/$(STATIC_TARGET)' \
	 NATIVE_REFERENCE='$(ADJACENT_REFERENCE_OBJECT)' NATIVE_METADATA='$(ADJACENT_REFERENCE_METADATA)' \
	 NATIVE_WORK='$(BUILD_DIR)/adjacent-native-controls' python3 tools/check-adjacent-native-controls.py
check-adjacent-compat: $(ADJACENT_COMPARE) $(ADJACENT_REFERENCE_PROBE)
	@python3 tools/check-adjacent-compat.py $(ADJACENT_COMPARE) --baseline-metadata "$(ADJACENT_REFERENCE_METADATA)"
	@$(ADJACENT_REFERENCE_PROBE) > $(BUILD_DIR)/adjacent-prior.actual && python3 tools/check-adjacent-output.py $(BUILD_DIR)/adjacent-prior.actual
bench-adjacent-prior: $(ADJACENT_REFERENCE_BENCH)
	@$(ADJACENT_REFERENCE_BENCH)

ADJACENT_PROBE := $(APP_DIR)/tools/probe-adjacent$(EXE_EXTENSION)
$(ADJACENT_PROBE): tools/probe-adjacent.c tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-adjacent-special
check-adjacent-special: $(ADJACENT_PROBE)
	@$(ADJACENT_PROBE) > $(BUILD_DIR)/adjacent-special.actual && \
	 python3 tools/check-adjacent-output.py $(BUILD_DIR)/adjacent-special.actual

FLOATSCALE_PROBE := $(APP_DIR)/tools/probe-float-scale$(EXE_EXTENSION)
$(FLOATSCALE_PROBE): tools/probe-float-scale.c tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-floatscale-special
check-floatscale-special: $(FLOATSCALE_PROBE)
	@$(FLOATSCALE_PROBE) > $(BUILD_DIR)/floatscale-special.actual && \
	 python3 tools/check-floatscale-output.py $(BUILD_DIR)/floatscale-special.actual

BENCH_PROBE_INTROUND := $(APP_DIR)/tools/bench-intround$(EXE_EXTENSION)
$(BENCH_PROBE_INTROUND): tools/bench-intround.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)

INTROUND_PROBE := $(APP_DIR)/tools/probe-intround$(EXE_EXTENSION)
$(INTROUND_PROBE): tools/probe-intround.c tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-intround-special
check-intround-special: $(INTROUND_PROBE)
	@$(INTROUND_PROBE) > $(BUILD_DIR)/intround-special.actual && \
	 python3 tools/check-intround-output.py $(BUILD_DIR)/intround-special.actual

ATANF_COMPAT_PROBE := $(APP_DIR)/tools/compare-atanf$(EXE_EXTENSION)
$(ATANF_COMPAT_PROBE): tools/compare-atanf.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-atanf-compat
check-atanf-compat: $(ATANF_COMPAT_PROBE)
	@python3 tools/check-atanf-compat.py $(ATANF_COMPAT_PROBE)

ATANF_SPECIAL_PROBE := $(APP_DIR)/tools/probe-atanf-special$(EXE_EXTENSION)
$(ATANF_SPECIAL_PROBE): tools/probe-atanf-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-atanf-special
check-atanf-special: $(ATANF_SPECIAL_PROBE) tests/corpus/atanf-special.hash
	@$(ATANF_SPECIAL_PROBE) > $(BUILD_DIR)/atanf-special.actual && \
	 cmp tests/corpus/atanf-special.hash $(BUILD_DIR)/atanf-special.actual && \
	 cat $(BUILD_DIR)/atanf-special.actual

BENCH_PROBE_ADJACENT := $(APP_DIR)/tools/bench-adjacent$(EXE_EXTENSION)
$(BENCH_PROBE_ADJACENT): tools/bench-adjacent.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-adjacent
bench-adjacent: $(BENCH_PROBE_ADJACENT)
	@$(BENCH_PROBE_ADJACENT)

BENCH_PROBE_FLOATSCALE := $(APP_DIR)/tools/bench-floatscale$(EXE_EXTENSION)
$(BENCH_PROBE_FLOATSCALE): tools/bench-floatscale.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-floatscale
bench-floatscale: $(BENCH_PROBE_FLOATSCALE)
	@$(BENCH_PROBE_FLOATSCALE)

BENCH_PROBE_ATANF := $(APP_DIR)/tools/bench-atanf$(EXE_EXTENSION)
$(BENCH_PROBE_ATANF): tools/bench-atanf.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)

BENCH_PROBE_ATAN2F := $(APP_DIR)/tools/bench-atan2f$(EXE_EXTENSION)
ATAN2F_SPECIAL_PROBE := $(APP_DIR)/tools/probe-atan2f-special$(EXE_EXTENSION)
$(BENCH_PROBE_ATAN2F): tools/bench-atan2f.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(ATAN2F_SPECIAL_PROBE): tools/probe-atan2f-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

.PHONY: check-atan2f-special
check-atan2f-special: $(ATAN2F_SPECIAL_PROBE) tests/corpus/atan2f-special.hash
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(ATAN2F_SPECIAL_PROBE) > $(BUILD_DIR)/atan2f-special.actual && \
	 cmp tests/corpus/atan2f-special.hash $(BUILD_DIR)/atan2f-special.actual && \
	 cat $(BUILD_DIR)/atan2f-special.actual

FLOATTRIG_WIDE_PROBE := $(APP_DIR)/tools/probe-floattrig-wide$(EXE_EXTENSION)
$(FLOATTRIG_WIDE_PROBE): tools/probe-floattrig-wide.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP) | $(APP_DIR)/$(TARGET) $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

.PHONY: check-floattrig-wide
check-floattrig-wide: $(FLOATTRIG_WIDE_PROBE) ## Compare wide float trig results and state with the double baseline
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(FLOATTRIG_WIDE_PROBE)

FLOATBASIC_SPECIAL_PROBE := $(APP_DIR)/tools/probe-floatbasic-special$(EXE_EXTENSION)

$(FLOATBASIC_SPECIAL_PROBE): tools/probe-floatbasic-special.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

check-floatbasic-special: $(FLOATBASIC_SPECIAL_PROBE) ## Check raw binary32 NaN, sign and exception contracts (also usable under emulation)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(FLOATBASIC_SPECIAL_PROBE)

$(BENCH_PROBE_FLOATBASIC): tools/bench-floatbasic.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

# src/bigint/job.c again, with its thresholds as variables the bench sets; it
# comes ahead of the archive, which is linked without --whole-archive so that
# the archive's own job object is not drawn in beside it.
$(BENCH_PROBE_BIGINT): tools/bench-bigint.c src/bigint/job.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DGMATH_BUILD -DGMATH_BIGINT_TUNABLE $(INCLUDE) -o $@ tools/bench-bigint.c \
		src/bigint/job.c $(TEST_LINK_FLAGS) $(APP_DIR)/$(STATIC_TARGET) $(DEP_LIBS) -lm

bench-bigint: $(BENCH_PROBE_BIGINT) ## Time the big-integer methods against each other, for the thresholds (a measurement, not a test)
	$(BENCH_PROBE_BIGINT) thresholds

$(BENCH_PROBE_CBRT): tools/bench-cbrt.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(BENCH_PROBE_DECIMAL): tools/bench-decimal.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP) | $(APP_DIR)/$(TARGET) $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY)

$(BENCH_PROBE_EXP2): tools/bench-exp2.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(BENCH_PROBE_LOGBASE): tools/bench-logbase.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(BENCH_PROBE_EXTREMA): tools/bench-extrema.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(BENCH_PROBE_REMAINDER): tools/bench-remainder.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(BENCH_PROBE): tools/bench-trig.c $(APP_DIR)/$(STATIC_TARGET) \
		$(FLAGS_STAMP) | $(APP_DIR)/$(TARGET) $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

$(BENCH_PROBE_ELEM): tools/bench-elementary.c $(APP_DIR)/$(STATIC_TARGET) \
		$(FLAGS_STAMP) | $(APP_DIR)/$(TARGET) $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(TEST_LINK_FLAGS) $(SELF_LIBRARY) -lm

bench: $(BENCH_PROBE) $(BENCH_PROBE_ELEM) $(BENCH_PROBE_REMAINDER) $(BENCH_PROBE_EXTREMA) $(BENCH_PROBE_LOGBASE) $(BENCH_PROBE_EXP2) $(BENCH_PROBE_CBRT) $(BENCH_PROBE_FLOATBASIC) $(BENCH_PROBE_FLOATTRIG) $(BENCH_PROBE_DECIMAL) ## Time math functions against host libm, per argument range (a measurement, not a test)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_ELEM) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_REMAINDER) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_EXTREMA) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_LOGBASE) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_EXP2) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_CBRT) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_FLOATBASIC) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_FLOATTRIG) $(BENCH_REPEATS)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(BENCH_PROBE_DECIMAL) $(BENCH_REPEATS)

check-corpus-hash: $(HASH_PROBE) ## Fail if the hash over the trig corpus is not the committed one (AD-17)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" tools/check-corpus-hash.sh $(HASH_PROBE) $(CORPUS_DIR) $(CORPUS_DIR)/trig.hash

.PHONY: check-trig-bounds
check-trig-bounds: ## Prove how close a double comes to a multiple of pi/2, and to a midpoint for the small arguments
	@python3 tools/oracle/check_closest_multiple.py
	@python3 tools/oracle/check_tiny_breakpoints.py

corpus-hash-update: $(HASH_PROBE) ## Rewrite tests/corpus/trig.hash from this build (after a deliberate change)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(HASH_PROBE) $(CORPUS_DIR) | awk 'BEGIN{print "# FNV-1a 64 over the little-endian bytes of every result, sin cos tan atan2 exp log pow hypot sqrt floor ceil trunc round rint fabs copysign scalbn frexp ilogb, in corpus order."; print "# `hash` and `count` are over all nineteen; each `fn` line is one function alone; sqrt_portable, sqrt_hardware and ldexp are variants, outside the total, that must equal sqrt and scalbn; decimal_parse (bits, flags, bytes consumed), decimal_shortest, decimal_digits and radix_digits (sign, digits, exponent), sum (result bits) and binary16 (bits, and the double they widen to) are outside the total too."; print "# Written by `make corpus-hash-update`; checked by check-corpus-hash, testTrig, testElementary and the cross-target scripts."} $$1=="math.trig.hash"{print "hash " $$2} $$1=="math.trig.count"{print "count " $$2} $$1 ~ /^math\.[a-z0-9_]+\.hash$$/ && $$1!="math.trig.hash"{split($$1,a,"."); h[a[2]]=$$2; o[++n]=a[2]} $$1 ~ /^math\.[a-z0-9_]+\.count$$/ && $$1!="math.trig.count"{split($$1,a,"."); c[a[2]]=$$2} END{for(i=1;i<=n;i++) print "fn " o[i] " " h[o[i]] " " c[o[i]]}' > $(CORPUS_DIR)/trig.hash
	@cat $(CORPUS_DIR)/trig.hash

CHECK_PLANTED_PARTS := check-planted-exact check-planted-decimal check-planted-remainder check-planted-extrema check-planted-logbase check-planted-exp2 check-planted-exp2f check-planted-expf check-planted-logf check-planted-log10f check-planted-hypotf check-planted-atan2f check-planted-cbrt check-planted-floatbasic check-planted-floattrig
check-planted: $(CHECK_PLANTED_PARTS) $(OBJ_DIR)/tests/test_trig.o $(OBJ_DIR)/tests/test_elementary.o $(HASH_PROBE) $(LIBOBJECTS) ## Fail unless each planted defect fails its tests and the control passes
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_trig.o' PLANT_PROBE_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 PLANT_CXX_INCLUDE='$(INCLUDE) -Itests' \
	 PLANT_PROBE='$(HASH_PROBE)' PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_DECIMAL_OBJS='$(filter $(OBJ_DIR)/decimal/%.o,$(LIBOBJECTS))' PLANT_WORK='$(BUILD_DIR)/planted' \
	 PLANT_OTHER_OBJS='$(filter-out $(OBJ_DIR)/elementary/trig.o,$(filter $(OBJ_DIR)/elementary/%.o,$(LIBOBJECTS)))' \
	 PLANT_JOBS='$(PLANT_JOBS)' \
	 python3 tools/check-planted.py
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_elementary.o' PLANT_PROBE_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 PLANT_CXX_INCLUDE='$(INCLUDE) -Itests' \
	 PLANT_PROBE='$(HASH_PROBE)' PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_DECIMAL_OBJS='$(filter $(OBJ_DIR)/decimal/%.o,$(LIBOBJECTS))' PLANT_WORK='$(BUILD_DIR)/planted-elem' \
	 PLANT_TRIG_OBJ='$(OBJ_DIR)/elementary/trig.o' PLANT_OBJ_DIR='$(OBJ_DIR)/elementary' PLANT_JOBS='$(PLANT_JOBS)' \
	 python3 tools/check-planted-elem.py

.PHONY: check-decimal-table
check-decimal-table: ## Fail unless the powers of ten are the generator's, with their bounds and exponents proven
	@python3 tools/gen_decimal_pow10.py --check

check-planted-decimal: $(OBJ_DIR)/tests/test_decimal.o $(LIBOBJECTS) ## Fail unless each planted defect in the decimal conversions fails testDecimal (and the corpus hash) and the control passes
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(DEP_LIBS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_decimal.o' PLANT_PROBE_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 PLANT_OTHER_OBJS='$(filter-out $(OBJ_DIR)/decimal/parse.o $(OBJ_DIR)/decimal/shortest.o,$(LIBOBJECTS))' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-decimal' PLANT_JOBS='$(PLANT_JOBS)' \
	 python3 tools/check-planted-decimal.py

check-planted-bigint: $(LIBOBJECTS) ## Fail unless the bounded-work test passes under the work probe and fails for each planted defect in the job accounting
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_CXX_INCLUDE='$(INCLUDE) -Itests' \
	 PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(DEP_LIBS) $(GTEST_FLAGS)' \
	 PLANT_OTHER_OBJS='$(filter-out $(OBJ_DIR)/bigint/job.o,$(LIBOBJECTS))' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-bigint' \
	 python3 tools/check-planted-bigint.py

check-bigint-subquadratic: $(LIBOBJECTS) ## Fail unless the corpus and the work bound hold with every subquadratic method taken at its smallest size, and each planted defect in them is caught
	@python3 tools/gen_ntt_constants.py --check src/bigint/job.c
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_CXX_INCLUDE='$(INCLUDE) -Itests' \
	 PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(DEP_LIBS) $(GTEST_FLAGS)' \
	 PLANT_OTHER_OBJS='$(filter-out $(OBJ_DIR)/bigint/job.o,$(LIBOBJECTS))' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/subquadratic-bigint' \
	 PLANT_CORPUS_DIR='tests/corpus' python3 tools/check-bigint-subquadratic.py

check-planted-exact: $(OBJ_DIR)/tests/test_basic.o $(HASH_PROBE) $(LIBOBJECTS) ## Fail unless each planted defect in sqrt, the rounding and the exponent functions fails testBasic or the corpus hash
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_basic.o' PLANT_PROBE_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 PLANT_CXX_INCLUDE='$(INCLUDE) -Itests' \
	 PLANT_PROBE='$(HASH_PROBE)' PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_DECIMAL_OBJS='$(filter $(OBJ_DIR)/decimal/%.o,$(LIBOBJECTS))' PLANT_WORK='$(BUILD_DIR)/planted-exact' \
	 PLANT_TRIG_OBJ='$(OBJ_DIR)/elementary/trig.o' PLANT_OBJ_DIR='$(OBJ_DIR)/elementary' PLANT_JOBS='$(PLANT_JOBS)' \
	 python3 tools/check-planted-exact.py

check-planted-remainder: $(OBJ_DIR)/tests/test_remainder.o $(LIBOBJECTS) $(HASH_PROBE) ## Require each remainder mutation to fail and its control to pass
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_remainder.o' \
	 PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-remainder' \
	 python3 tools/check-planted-remainder.py

check-planted-extrema: $(OBJ_DIR)/tests/test_extrema.o $(LIBOBJECTS) $(HASH_PROBE) ## Require each extrema mutation and supplemental hash corruption to fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_extrema.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-extrema' \
	 python3 tools/check-planted-extrema.py

check-planted-logbase: $(OBJ_DIR)/tests/test_logbase.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove log-base implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_logbase.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-logbase' \
	 python3 tools/check-planted-logbase.py

oracle-fit-logbase: ## Regenerate the split base-logarithm reciprocals in the pinned image
	@$(ORACLE) fit-logbase > src/elementary/logbase_constants.h.new && mv src/elementary/logbase_constants.h.new src/elementary/logbase_constants.h

oracle-logbase: ## Regenerate committed base-logarithm corpora in the pinned image
	@$(ORACLE) logbase --out $(CORPUS_DIR) --seed 20261026 --count 3000

check-planted-exp2: $(OBJ_DIR)/tests/test_exp2.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove exp2 implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_exp2.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-exp2' \
	 python3 tools/check-planted-exp2.py

check-planted-exp2f: $(OBJ_DIR)/tests/test_exp2f.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove exp2f implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_exp2f.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-exp2f' \
	 python3 tools/check-planted-exp2f.py
check-planted-expf: $(OBJ_DIR)/tests/test_expf.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove expf implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_expf.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-expf' \
	 python3 tools/check-planted-expf.py
check-planted-logf: $(OBJ_DIR)/tests/test_logf.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove logf implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_logf.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-logf' \
	 python3 tools/check-planted-logf.py

check-planted-log10f: $(OBJ_DIR)/tests/test_log10f.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove log10f implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_log10f.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-log10f' \
	 python3 tools/check-planted-log10f.py

check-planted-hypotf: $(OBJ_DIR)/tests/test_hypotf.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove hypotf implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_hypotf.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-hypotf' \
	 python3 tools/check-planted-hypotf.py

check-planted-atan2f: $(OBJ_DIR)/tests/test_atan2f.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove atan2f implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_atan2f.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-atan2f' \
	 python3 tools/check-planted-atan2f.py

oracle-exp2: ## Regenerate committed binary exponential references in the pinned image
	@$(ORACLE) exp2 --out $(CORPUS_DIR) --seed 20261026 --count 3000

check-exp2-oracle: $(APP_DIR)/testExp2$(EXE_EXTENSION) ## Check committed and fresh exp2 references (skip fresh loudly without the pinned image)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testExp2$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-exp2-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-exp2 --out $(BUILD_DIR)/oracle-exp2 --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) exp2 --out $(BUILD_DIR)/exp2-committed --seed 20261026 --count 3000 && \
	   cmp tests/corpus/exp2.corpus $(BUILD_DIR)/exp2-committed/exp2.corpus && \
	   GMATH_EXP2_CORPUS_DIR=$(BUILD_DIR)/oracle-exp2 LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	   $(APP_DIR)/testExp2$(EXE_EXTENSION) --gtest_brief=1 \
	   || { printf 'check-exp2-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-exp2-oracle: SKIPPED fresh reference and committed regeneration; committed corpus still checked\n'; \
	 else exit $$rc; fi

oracle-exp2f: ## Regenerate committed binary exponential references in the pinned image
	@$(ORACLE) exp2f --out $(CORPUS_DIR) --seed 20261027 --count 3000

check-exp2f-oracle: $(APP_DIR)/testExp2f$(EXE_EXTENSION) ## Check committed and fresh exp2f references (skip fresh loudly without the pinned image)
	@python3 tools/check-exp2f-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testExp2f$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-exp2f-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-exp2f --out $(BUILD_DIR)/oracle-exp2f --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) exp2f --out $(BUILD_DIR)/exp2f-committed --seed 20261027 --count 3000 && \
	   cmp tests/corpus/exp2f.corpus $(BUILD_DIR)/exp2f-committed/exp2f.corpus && \
	   GMATH_EXP2F_CORPUS_DIR=$(BUILD_DIR)/oracle-exp2f LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	   $(APP_DIR)/testExp2f$(EXE_EXTENSION) --gtest_brief=1 \
	   || { printf 'check-exp2f-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-exp2f-oracle: SKIPPED fresh reference and committed regeneration; committed corpus still checked\n'; \
	 else exit $$rc; fi

oracle-expf: ## Regenerate committed binary32 natural-exponential references in the pinned image
	@$(ORACLE) expf --out $(CORPUS_DIR) --seed 20261027 --count 3000

check-expf-oracle: $(APP_DIR)/testExpf$(EXE_EXTENSION) ## Check committed and fresh expf references (skip fresh loudly without the pinned image)
	@python3 tools/check-expf-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testExpf$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-expf-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-expf --out $(BUILD_DIR)/oracle-expf --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) expf --out $(BUILD_DIR)/expf-committed --seed 20261027 --count 3000 && \
	   cmp tests/corpus/expf.corpus $(BUILD_DIR)/expf-committed/expf.corpus && \
	   GMATH_EXPF_CORPUS_DIR=$(BUILD_DIR)/oracle-expf LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	   $(APP_DIR)/testExpf$(EXE_EXTENSION) --gtest_brief=1 \
	   || { printf 'check-expf-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-expf-oracle: SKIPPED fresh reference and committed regeneration; committed corpus still checked\n'; \
	 else exit $$rc; fi

oracle-logf: ## Regenerate committed binary32 natural-logarithm references in the pinned image
	@$(ORACLE) logf --out $(CORPUS_DIR) --seed 20261027 --count 3000

check-logf-oracle: $(APP_DIR)/testLogf$(EXE_EXTENSION) ## Check committed and fresh logf references (skip fresh loudly without the pinned image)
	@python3 tools/check-logf-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testLogf$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-logf-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-logf --out $(BUILD_DIR)/oracle-logf --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) logf --out $(BUILD_DIR)/logf-committed --seed 20261027 --count 3000 && \
	   cmp tests/corpus/logf.corpus $(BUILD_DIR)/logf-committed/logf.corpus && \
	   GMATH_LOGF_CORPUS_DIR=$(BUILD_DIR)/oracle-logf LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	   $(APP_DIR)/testLogf$(EXE_EXTENSION) --gtest_brief=1 \
	   || { printf 'check-logf-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-logf-oracle: SKIPPED fresh reference and committed regeneration; committed corpus still checked\n'; \
	 else exit $$rc; fi

oracle-log10f: ## Regenerate committed binary32 base-ten-logarithm references in the pinned image
	@$(ORACLE) log10f --out $(CORPUS_DIR) --seed 20261027 --count 3000

check-log10f-oracle: $(APP_DIR)/testLog10f$(EXE_EXTENSION) ## Check committed and fresh log10f references (skip fresh loudly without the pinned image)
	@python3 tools/check-log10f-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testLog10f$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-log10f-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-log10f --out $(BUILD_DIR)/oracle-log10f --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) budget-log10f && \
	   $(ORACLE) log10f --out $(BUILD_DIR)/log10f-committed --seed 20261027 --count 3000 && \
	   cmp tests/corpus/log10f.corpus $(BUILD_DIR)/log10f-committed/log10f.corpus && \
	   LD_LIBRARY_PATH="$(TEST_LD_PATH)" python3 tools/check-planted-log10f.py --verify-fresh \
	     "$(abspath $(APP_DIR)/testLog10f$(EXE_EXTENSION))" "$(abspath $(BUILD_DIR)/oracle-log10f)" \
	     "$$seed" 3000 "$(abspath $(BUILD_DIR)/log10f-fresh-selection)" \
	   || { printf 'check-log10f-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-log10f-oracle: SKIPPED fresh reference, committed regeneration and pinned budget; committed corpus still checked\n'; \
	 else exit $$rc; fi

oracle-hypotf: ## Regenerate committed binary32 hypotenuse references in the pinned image
	@$(ORACLE) hypotf --out $(CORPUS_DIR) --seed 20261027 --count 3000

check-hypotf-oracle: $(APP_DIR)/testHypotf$(EXE_EXTENSION) ## Check committed and fresh hypotf references (skip fresh loudly without the pinned image)
	@python3 tools/check-hypotf-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testHypotf$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-hypotf-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-hypotf --out $(BUILD_DIR)/oracle-hypotf --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) budget-hypotf && \
	   $(ORACLE) hypotf --out $(BUILD_DIR)/hypotf-committed --seed 20261027 --count 3000 && \
	   cmp tests/corpus/hypotf.corpus $(BUILD_DIR)/hypotf-committed/hypotf.corpus && \
	   LD_LIBRARY_PATH="$(TEST_LD_PATH)" python3 tools/check-planted-hypotf.py --verify-fresh \
	     "$(abspath $(APP_DIR)/testHypotf$(EXE_EXTENSION))" "$(abspath $(BUILD_DIR)/oracle-hypotf)" \
	     "$$seed" 3000 "$(abspath $(BUILD_DIR)/hypotf-fresh-selection)" \
	   || { printf 'check-hypotf-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-hypotf-oracle: SKIPPED fresh reference, committed regeneration and pinned budget; committed corpus still checked\n'; \
	 else exit $$rc; fi

.PHONY: check-budget-optimization
check-budget-optimization: ## Reject optimized certificates and check normal pinned controls
	@python3 tools/check-budget-optimization.py

.PHONY: oracle-adjacent check-adjacent-oracle check-planted-adjacent
oracle-adjacent: ## Regenerate exact adjacent-value references
	@$(ORACLE) adjacent --out $(CORPUS_DIR) --seed 20261027 --count 2000

check-adjacent-oracle: $(APP_DIR)/testAdjacent$(EXE_EXTENSION) $(ADJACENT_PROBE)
	@python3 tools/check-adjacent-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testAdjacent$(EXE_EXTENSION) --gtest_brief=1
	@rc=0; seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 $(ORACLE) fresh-adjacent --out $(BUILD_DIR)/oracle-adjacent --seed $$seed --count 2000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) adjacent --out $(BUILD_DIR)/adjacent-committed --seed 20261027 --count 2000 && \
	   for f in nextafter-special.corpus nextafterf-special.corpus nextafter.corpus nextafterf.corpus adjacent-special.hash; do \
	     cmp tests/corpus/$$f $(BUILD_DIR)/adjacent-committed/$$f || exit 1; \
	   done && \
	   LD_LIBRARY_PATH="$(TEST_LD_PATH)" python3 tools/check-planted-adjacent.py --verify-fresh \
	     "$(abspath $(APP_DIR)/testAdjacent$(EXE_EXTENSION))" "$(abspath $(BUILD_DIR)/oracle-adjacent)" "$$seed" 2000 \
	   || exit 1; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-adjacent-oracle: SKIPPED fresh references and pinned regeneration; committed corpus checked\n'; \
	 else exit $$rc; fi

check-planted-adjacent: $(OBJ_DIR)/tests/test_adjacent.o $(LIBOBJECTS) $(ADJACENT_PROBE)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_adjacent.o' PLANT_RAW_PROBE='$(ADJACENT_PROBE)' PLANT_WORK='$(BUILD_DIR)/planted-adjacent' \
	 python3 tools/check-planted-adjacent.py

.PHONY: oracle-floatscale check-floatscale-oracle check-planted-floatscale
oracle-floatscale: ## Regenerate exact Float decomposition/scaling references
	@$(ORACLE) float_scale --out $(CORPUS_DIR) --seed 20261027 --count 1000

check-floatscale-oracle: $(APP_DIR)/testFloat_scale$(EXE_EXTENSION) $(FLOATSCALE_PROBE)
	@python3 tools/check-floatscale-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testFloat_scale$(EXE_EXTENSION) --gtest_brief=1
	@rc=0; seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 $(ORACLE) fresh-float_scale --out $(BUILD_DIR)/oracle-floatscale --seed $$seed --count 1000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) float_scale --out $(BUILD_DIR)/floatscale-committed --seed 20261027 --count 1000 && \
	   for f in float_scale.corpus scalbnf.corpus frexpf.corpus ilogbf.corpus float_scale-special.hash; do \
	     cmp tests/corpus/$$f $(BUILD_DIR)/floatscale-committed/$$f || exit 1; \
	   done && \
	   LD_LIBRARY_PATH="$(TEST_LD_PATH)" python3 tools/check-planted-floatscale.py --verify-fresh \
	     "$(abspath $(APP_DIR)/testFloat_scale$(EXE_EXTENSION))" "$(abspath $(BUILD_DIR)/oracle-floatscale)" "$$seed" 1000 \
	   || exit 1; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-floatscale-oracle: SKIPPED fresh references and pinned regeneration; committed corpus checked\n'; \
	 else exit $$rc; fi

check-planted-floatscale: $(OBJ_DIR)/tests/test_float_scale.o $(LIBOBJECTS) $(FLOATSCALE_PROBE)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_float_scale.o' PLANT_RAW_PROBE='$(FLOATSCALE_PROBE)' PLANT_WORK='$(BUILD_DIR)/planted-floatscale' \
	 python3 tools/check-planted-floatscale.py

.PHONY: oracle-intround check-intround-oracle check-planted-intround
oracle-intround: ## Regenerate exact integer-return rounding references
	@$(ORACLE) intround --out $(CORPUS_DIR) --seed 20261027 --count 3000

check-intround-oracle: $(APP_DIR)/testIntround$(EXE_EXTENSION)
	@python3 tools/check-intround-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testIntround$(EXE_EXTENSION) --gtest_brief=1
	@rc=0; seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 $(ORACLE) fresh-intround --out $(BUILD_DIR)/oracle-intround --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) intround --out $(BUILD_DIR)/intround-committed --seed 20261027 --count 3000 && \
	   for f in intround32.corpus intround64.corpus lround.corpus lroundf.corpus intround-long32.hash intround-long64.hash; do \
	     cmp tests/corpus/$$f $(BUILD_DIR)/intround-committed/$$f || exit 1; \
	   done && \
	   LD_LIBRARY_PATH="$(TEST_LD_PATH)" python3 tools/check-planted-intround.py --verify-fresh \
	     "$(abspath $(APP_DIR)/testIntround$(EXE_EXTENSION))" "$(abspath $(BUILD_DIR)/oracle-intround)" "$$seed" 3000 \
	   || exit 1; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-intround-oracle: SKIPPED fresh references and pinned regeneration; committed corpus checked\n'; \
	 else exit $$rc; fi

check-planted-intround: $(OBJ_DIR)/tests/test_intround.o $(LIBOBJECTS) $(INTROUND_PROBE)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_intround.o' PLANT_RAW_PROBE='$(INTROUND_PROBE)' PLANT_WORK='$(BUILD_DIR)/planted-intround' \
	 python3 tools/check-planted-intround.py

.PHONY: check-atanf-oracle oracle-atanf check-planted-atanf
check-planted-atanf: $(OBJ_DIR)/tests/test_atanf.o $(LIBOBJECTS)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_atanf.o' PLANT_WORK='$(BUILD_DIR)/planted-atanf' \
	 python3 tools/check-planted-atanf.py

oracle-atanf: ## Regenerate the independent unary binary32 arctangent corpus
	@$(ORACLE) atanf --out $(CORPUS_DIR) --seed 20261027 --count 5000

check-atanf-oracle: $(APP_DIR)/testAtanf$(EXE_EXTENSION) ## Check committed and optional fresh unary arctangent references
	@python3 tools/check-atanf-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testAtanf$(EXE_EXTENSION) --gtest_brief=1
	@rc=0; seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 $(ORACLE) fresh-atanf --out $(BUILD_DIR)/oracle-atanf --seed $$seed --count 5000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) atanf --out $(BUILD_DIR)/atanf-committed --seed 20261027 --count 5000 && \
	   cmp tests/corpus/atanf.corpus $(BUILD_DIR)/atanf-committed/atanf.corpus && \
	   LD_LIBRARY_PATH="$(TEST_LD_PATH)" python3 tools/check-planted-atanf.py --verify-fresh \
	     "$(abspath $(APP_DIR)/testAtanf$(EXE_EXTENSION))" "$(abspath $(BUILD_DIR)/oracle-atanf)" "$$seed" 5000 \
	   || exit 1; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-atanf-oracle: SKIPPED fresh reference and pinned regeneration; committed corpus checked\n'; \
	 else exit $$rc; fi

oracle-atan2f: ## Regenerate committed binary32 two-argument-arctangent references in the pinned image
	@$(ORACLE) atan2f --out $(CORPUS_DIR) --seed 20261027 --count 3000

check-atan2f-oracle: $(APP_DIR)/testAtan2f$(EXE_EXTENSION) ## Check committed and fresh atan2f references (skip fresh loudly without the pinned image)
	@python3 tools/check-atan2f-reference.py
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testAtan2f$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-atan2f-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-atan2f --out $(BUILD_DIR)/oracle-atan2f --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) budget-atan2f && \
	   $(ORACLE) atan2f --out $(BUILD_DIR)/atan2f-committed --seed 20261027 --count 3000 && \
	   cmp tests/corpus/atan2f.corpus $(BUILD_DIR)/atan2f-committed/atan2f.corpus && \
	   LD_LIBRARY_PATH="$(TEST_LD_PATH)" python3 tools/check-planted-atan2f.py --verify-fresh \
	     "$(abspath $(APP_DIR)/testAtan2f$(EXE_EXTENSION))" "$(abspath $(BUILD_DIR)/oracle-atan2f)" \
	     "$$seed" 3000 "$(abspath $(BUILD_DIR)/atan2f-fresh-selection)" \
	   || { printf 'check-atan2f-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-atan2f-oracle: SKIPPED fresh reference, committed regeneration and pinned budget; committed corpus still checked\n'; \
	 else exit $$rc; fi

check-planted-floattrig: $(OBJ_DIR)/tests/test_floattrig.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove floattrig implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_floattrig.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_CXX_INCLUDE='$(INCLUDE) -Itests' \
	 PLANT_TRIG_OBJ='$(OBJ_DIR)/elementary/trig.o $(OBJ_DIR)/elementary/trig_fused.o' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-floattrig' \
	 python3 tools/check-planted-floattrig.py

oracle-floattrig: ## Regenerate committed binary32 trig references in the pinned image
	@$(ORACLE) floattrig --out $(CORPUS_DIR) --seed 20261027 --count 3000

check-floattrig-oracle: $(APP_DIR)/testFloattrig$(EXE_EXTENSION) ## Check committed and fresh floattrig references (skip fresh loudly without the pinned image)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testFloattrig$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-floattrig-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-floattrig --out $(BUILD_DIR)/oracle-floattrig --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) fit-floattrig-reduce --out $(BUILD_DIR)/floattrig_reduce_table.h && \
	   cmp src/elementary/floattrig_reduce_table.h $(BUILD_DIR)/floattrig_reduce_table.h && \
	   $(ORACLE) floattrig --out $(BUILD_DIR)/floattrig-committed --seed 20261027 --count 3000 && \
	   for fn in sinf cosf tanf; do \
	     cmp tests/corpus/$$fn.corpus $(BUILD_DIR)/floattrig-committed/$$fn.corpus || exit 1; \
	   done && \
	   GMATH_FLOATTRIG_CORPUS_DIR=$(BUILD_DIR)/oracle-floattrig LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	   $(APP_DIR)/testFloattrig$(EXE_EXTENSION) --gtest_brief=1 \
	   || { printf 'check-floattrig-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-floattrig-oracle: SKIPPED fresh reference and committed regeneration; committed corpus still checked\n'; \
	 else exit $$rc; fi

check-planted-floatbasic: $(OBJ_DIR)/tests/test_floatbasic.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove floatbasic implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_floatbasic.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-floatbasic' \
	 python3 tools/check-planted-floatbasic.py

oracle-floatbasic: ## Regenerate committed binary32 basic references in the pinned image
	@$(ORACLE) floatbasic --out $(CORPUS_DIR) --seed 20261026 --count 3000

check-floatbasic-oracle: $(APP_DIR)/testFloatbasic$(EXE_EXTENSION) ## Check committed and fresh floatbasic references (skip fresh loudly without the pinned image)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testFloatbasic$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-floatbasic-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-floatbasic --out $(BUILD_DIR)/oracle-floatbasic --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) floatbasic --out $(BUILD_DIR)/floatbasic-committed --seed 20261026 --count 3000 && \
	   for fn in floorf ceilf truncf roundf rintf fabsf copysignf sqrtf; do \
	     cmp tests/corpus/$$fn.corpus $(BUILD_DIR)/floatbasic-committed/$$fn.corpus || exit 1; \
	   done && \
	   GMATH_FLOATBASIC_CORPUS_DIR=$(BUILD_DIR)/oracle-floatbasic LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	   $(APP_DIR)/testFloatbasic$(EXE_EXTENSION) --gtest_brief=1 \
	   || { printf 'check-floatbasic-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-floatbasic-oracle: SKIPPED fresh reference and committed regeneration; committed corpus still checked\n'; \
	 else exit $$rc; fi

check-planted-cbrt: $(OBJ_DIR)/tests/test_cbrt.o $(LIBOBJECTS) $(HASH_PROBE) ## Prove cbrt implementation, oracle and hash defects fail
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_cbrt.o' PLANT_PROBE='$(HASH_PROBE)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-cbrt' \
	 python3 tools/check-planted-cbrt.py

oracle-fit-cbrt: ## Regenerate the cube-root seed table in the pinned image
	@$(ORACLE) fit-cbrt > src/elementary/cbrt_table.h.tmp && mv src/elementary/cbrt_table.h.tmp src/elementary/cbrt_table.h

oracle-cbrt: ## Regenerate committed real cube-root references in the pinned image
	@$(ORACLE) cbrt --out $(CORPUS_DIR) --seed 20261026 --count 3000

check-cbrt-oracle: $(APP_DIR)/testCbrt$(EXE_EXTENSION) ## Check committed and fresh cbrt references (skip fresh loudly without the pinned image)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testCbrt$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-cbrt-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-cbrt --out $(BUILD_DIR)/oracle-cbrt --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) cbrt --out $(BUILD_DIR)/cbrt-committed --seed 20261026 --count 3000 && \
	   cmp tests/corpus/cbrt.corpus $(BUILD_DIR)/cbrt-committed/cbrt.corpus && \
	   $(ORACLE) fit-cbrt > $(BUILD_DIR)/cbrt-committed/cbrt_table.h && \
	   cmp src/elementary/cbrt_table.h $(BUILD_DIR)/cbrt-committed/cbrt_table.h && \
	   GMATH_CBRT_CORPUS_DIR=$(BUILD_DIR)/oracle-cbrt LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	   $(APP_DIR)/testCbrt$(EXE_EXTENSION) --gtest_brief=1 \
	   || { printf 'check-cbrt-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-cbrt-oracle: SKIPPED fresh reference and committed regeneration; committed corpus still checked\n'; \
	 else exit $$rc; fi

check-logbase-oracle: $(APP_DIR)/testLogbase$(EXE_EXTENSION) ## Check constants and a fresh logarithm sample (skip loudly without the pinned image)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testLogbase$(EXE_EXTENSION) --gtest_brief=1
	@mkdir -p $(BUILD_DIR); \
	 seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	 printf 'check-logbase-oracle: fresh seed %s\n' "$$seed"; \
	 $(ORACLE) fresh-logbase --out $(BUILD_DIR)/oracle-logbase --seed $$seed --count 3000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) logbase --out $(BUILD_DIR)/logbase-committed --seed 20261026 --count 3000 && \
	   cmp tests/corpus/log2.corpus $(BUILD_DIR)/logbase-committed/log2.corpus && \
	   cmp tests/corpus/log10.corpus $(BUILD_DIR)/logbase-committed/log10.corpus && \
	   cmp tests/corpus/log2f.corpus $(BUILD_DIR)/logbase-committed/log2f.corpus && \
	   $(ORACLE) fit-logbase > $(BUILD_DIR)/logbase_constants.h && \
	   cmp src/elementary/logbase_constants.h $(BUILD_DIR)/logbase_constants.h && \
	   GMATH_LOGBASE_CORPUS_DIR=$(BUILD_DIR)/oracle-logbase LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	   $(APP_DIR)/testLogbase$(EXE_EXTENSION) --gtest_brief=1 \
	   || { printf 'check-logbase-oracle: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
	 elif [ $$rc -eq 3 ]; then \
	   printf 'check-logbase-oracle: SKIPPED fresh reference and constant regeneration; committed corpus still checked\n'; \
	 else exit $$rc; fi

check-extrema-corpus: $(APP_DIR)/testExtrema$(EXE_EXTENSION) ## Reproduce exact extrema corpus and check a fresh sample in all rounding modes
	@python3 tools/oracle/gen_corpus_extrema.py --out $(BUILD_DIR)/extrema-committed --seed 20261026 --count 3000
	@for n in fmin fmax fminf fmaxf; do \
	 cmp tests/corpus/$$n.corpus $(BUILD_DIR)/extrema-committed/$$n.corpus || exit 1; done
	@seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 printf 'check-extrema-corpus: fresh seed %s\n' "$$seed"; \
	 python3 tools/oracle/gen_corpus_extrema.py --out $(BUILD_DIR)/oracle-extrema --seed $$seed --count 3000 && \
	 GMATH_EXTREMA_CORPUS_DIR=$(BUILD_DIR)/oracle-extrema \
	 LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testExtrema$(EXE_EXTENSION) --gtest_brief=1 \
	 || { printf 'check-extrema-corpus: FAIL with seed %s\n' "$$seed" >&2; exit 1; }

check-remainder-corpus: $(APP_DIR)/testRemainder$(EXE_EXTENSION) ## Reproduce the exact rational corpus and check a fresh sample without a container
	@python3 tools/oracle/gen_corpus_remainder.py --out $(BUILD_DIR)/remainder-committed --seed 20261026 --count 3000
	@cmp tests/corpus/fmod.corpus $(BUILD_DIR)/remainder-committed/fmod.corpus
	@cmp tests/corpus/fmodf.corpus $(BUILD_DIR)/remainder-committed/fmodf.corpus
	@seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 printf 'check-remainder-corpus: fresh seed %s\n' "$$seed"; \
	 python3 tools/oracle/gen_corpus_remainder.py --out $(BUILD_DIR)/oracle-remainder --seed $$seed --count 3000 && \
	 GMATH_REMAINDER_CORPUS_DIR=$(BUILD_DIR)/oracle-remainder \
	 LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testRemainder$(EXE_EXTENSION) --gtest_brief=1 \
	 || { printf 'check-remainder-corpus: FAIL with seed %s\n' "$$seed" >&2; exit 1; }

check-bigint-corpus: $(APP_DIR)/testBigint$(EXE_EXTENSION) ## Reproduce the big-integer corpora from Python's integers and check a fresh sample
	@mkdir -p $(BUILD_DIR)/bigint-committed $(BUILD_DIR)/bigint-fresh
	@python3 tools/oracle/gen_corpus_bigint.py $(BUILD_DIR)/bigint-committed/bigint.corpus
	@cmp tests/corpus/bigint.corpus $(BUILD_DIR)/bigint-committed/bigint.corpus
	@python3 tools/oracle/gen_corpus_bigint_large.py $(BUILD_DIR)/bigint-committed/bigint-large.corpus
	@cmp tests/corpus/bigint-large.corpus $(BUILD_DIR)/bigint-committed/bigint-large.corpus
	@seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 printf 'check-bigint-corpus: fresh seed %s\n' "$$seed"; \
	 python3 tools/oracle/gen_corpus_bigint.py $(BUILD_DIR)/bigint-fresh/bigint.corpus $$seed && \
	 python3 tools/oracle/gen_corpus_bigint_large.py $(BUILD_DIR)/bigint-fresh/bigint-large.corpus $$seed && \
	 GMATH_BIGINT_CORPUS_DIR=$(BUILD_DIR)/bigint-fresh \
	 LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testBigint$(EXE_EXTENSION) --gtest_brief=1 --gtest_filter='Corpus.*:LargeCorpus.*' \
	 || { printf 'check-bigint-corpus: FAIL with seed %s\n' "$$seed" >&2; exit 1; }

check-radix-corpus: $(APP_DIR)/testRadix$(EXE_EXTENSION) ## Reproduce the radix-literal corpus from Python's integers and check a fresh sample
	@mkdir -p $(BUILD_DIR)/radix-committed $(BUILD_DIR)/radix-fresh
	@python3 tools/oracle/gen_corpus_radix.py $(BUILD_DIR)/radix-committed/radix.corpus
	@cmp tests/corpus/radix.corpus $(BUILD_DIR)/radix-committed/radix.corpus
	@seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 printf 'check-radix-corpus: fresh seed %s\n' "$$seed"; \
	 python3 tools/oracle/gen_corpus_radix.py $(BUILD_DIR)/radix-fresh/radix.corpus $$seed && \
	 GMATH_RADIX_CORPUS_DIR=$(BUILD_DIR)/radix-fresh \
	 LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testRadix$(EXE_EXTENSION) --gtest_brief=1 --gtest_filter='RadixCorpus.*' \
	 || { printf 'check-radix-corpus: FAIL with seed %s\n' "$$seed" >&2; exit 1; }

NUMBER_TESTS := $(APP_DIR)/testDigits$(EXE_EXTENSION) $(APP_DIR)/testSum$(EXE_EXTENSION) $(APP_DIR)/testBinary16$(EXE_EXTENSION)

check-number-corpus: $(NUMBER_TESTS) ## Reproduce the digit, sum and binary16 corpora from exact rationals and check a fresh sample
	@mkdir -p $(BUILD_DIR)/number-committed $(BUILD_DIR)/number-fresh
	@python3 tools/oracle/gen_corpus_numbers.py $(BUILD_DIR)/number-committed
	@for name in decimal_digits radix_digits sum binary16; do \
	 cmp tests/corpus/$$name.corpus $(BUILD_DIR)/number-committed/$$name.corpus || exit 1; done
	@python3 tools/oracle/gen_corpus_hypot_n.py | cmp - tests/corpus/hypot-n.corpus
	@seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; \
	 printf 'check-number-corpus: fresh seed %s\n' "$$seed"; \
	 python3 tools/oracle/gen_corpus_numbers.py $(BUILD_DIR)/number-fresh $$seed || exit 1; \
	 for t in $(NUMBER_TESTS); do \
	 GMATH_NUMBER_CORPUS_DIR=$(BUILD_DIR)/number-fresh LD_LIBRARY_PATH="$(TEST_LD_PATH)" $$t --gtest_brief=1 --gtest_filter='*Corpus*' \
	 || { printf 'check-number-corpus: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; done

# A comma-decimal locale is made here rather than hoped for.  The control runs
# the same tests with the locale missing and requires them to fail, so a test
# that stopped asking for it cannot pass.
check-number-locale: $(NUMBER_TESTS) ## Fail unless the number conversions give the same bits under a comma-decimal locale
ifeq ($(OS_NAME), Linux)
	@rm -rf $(BUILD_DIR)/locales; mkdir -p $(BUILD_DIR)/locales/none
	@localedef -i de_DE -f UTF-8 $(BUILD_DIR)/locales/de_DE.UTF-8
	@for t in $(NUMBER_TESTS); do \
	 if LOCPATH=$(abspath $(BUILD_DIR)/locales/none) GMATH_REQUIRE_COMMA_LOCALE=1 LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	    $$t --gtest_brief=1 --gtest_filter='*CommaDecimalLocale*' >$(BUILD_DIR)/locales/control.log 2>&1; then \
	   printf 'check-number-locale: %s passed with no comma locale to be had\n' "$$t" >&2; exit 1; fi; \
	 LOCPATH=$(abspath $(BUILD_DIR)/locales) GMATH_REQUIRE_COMMA_LOCALE=1 LD_LIBRARY_PATH="$(TEST_LD_PATH)" \
	    $$t --gtest_brief=1 --gtest_filter='*CommaDecimalLocale*' || exit 1; \
	 printf 'check-number-locale: %s passes under de_DE.UTF-8 and fails without it\n' "$$t"; done
else
	@printf 'check-number-locale: skipped (Linux only)\n'
endif

check-planted-numbers: $(OBJ_DIR)/tests/test_hypot_n.o $(OBJ_DIR)/tests/test_digits.o $(OBJ_DIR)/tests/test_sum.o $(OBJ_DIR)/tests/test_binary16.o $(LIBOBJECTS) ## Fail unless each planted defect in the digit, sum and binary16 code fails its test and the controls pass
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(DEP_LIBS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ_DIR='$(OBJ_DIR)/tests' PLANT_OBJ_DIR='$(OBJ_DIR)' PLANT_OBJS='$(LIBOBJECTS)' \
	 PLANT_LD_PATH='$(TEST_LD_PATH)' PLANT_WORK='$(BUILD_DIR)/planted-numbers' \
	 python3 tools/check-planted-numbers.py

check-oracle-fresh: $(APP_DIR)/testTrig$(EXE_EXTENSION) $(APP_DIR)/testElementary$(EXE_EXTENSION) $(APP_DIR)/testBasic$(EXE_EXTENSION) $(APP_DIR)/testDecimal$(EXE_EXTENSION) ## Check a sample drawn now against the oracle (skips loudly without the container)
	@mkdir -p $(BUILD_DIR); rm -rf $(BUILD_DIR)/oracle-fresh; \
	seed=$${GMATH_ORACLE_SEED:-$$(date +%s)}; rc=0; \
	$(ORACLE) fresh --out $(BUILD_DIR)/oracle-fresh --seed $$seed || rc=$$?; \
	if [ $$rc -eq 0 ]; then \
		printf 'check-oracle-fresh: seed %s\n' "$$seed"; \
		GMATH_TRIG_CORPUS_DIR=$(BUILD_DIR)/oracle-fresh GMATH_TRIG_MIN_ENTRIES=2000 \
			LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testTrig$(EXE_EXTENSION) --gtest_brief=1 --gtest_filter=Trig.CorpusIsCorrectlyRounded \
			|| { printf 'check-oracle-fresh: FAIL with seed %s\n' "$$seed" >&2; exit 1; }; \
		GMATH_TRIG_CORPUS_DIR=$(BUILD_DIR)/oracle-fresh GMATH_TRIG_MIN_ENTRIES=2000 \
			LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testElementary$(EXE_EXTENSION) --gtest_brief=1 --gtest_filter=Elementary.CorpusIsWithinOneUlp \
			|| { printf 'check-oracle-fresh: FAIL (testElementary) with seed %s\n' "$$seed" >&2; exit 1; }; \
		GMATH_TRIG_CORPUS_DIR=$(BUILD_DIR)/oracle-fresh GMATH_TRIG_MIN_ENTRIES=1000 \
			LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testBasic$(EXE_EXTENSION) --gtest_brief=1 --gtest_filter=Basic.CorpusIsExact \
			|| { printf 'check-oracle-fresh: FAIL (testBasic) with seed %s\n' "$$seed" >&2; exit 1; }; \
		GMATH_TRIG_CORPUS_DIR=$(BUILD_DIR)/oracle-fresh GMATH_TRIG_MIN_ENTRIES=1000 \
			LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testDecimal$(EXE_EXTENSION) --gtest_brief=1 --gtest_filter='DecimalCorpus.*' \
			|| { printf 'check-oracle-fresh: FAIL (testDecimal) with seed %s\n' "$$seed" >&2; exit 1; }; \
	elif [ $$rc -eq 3 ]; then \
		printf 'check-oracle-fresh: SKIPPED (no oracle container here); the committed corpus was checked by testTrig, testElementary, testBasic and testDecimal\n'; \
	else exit $$rc; fi

oracle-build: ## Build the oracle image from its pinned Containerfile
	podman build -t ghoti-math-oracle-mpfr:2.3.2 \
		-f tools/oracle/containers/mpfr/Containerfile tools/oracle/containers/mpfr

oracle-version: ## Fail unless the oracle image is present and matches its pin
	@GHOTI_ORACLE_REQUIRED=1 $(ORACLE) version

oracle-fit: ## Regenerate src/elementary/trig_tables.h (reduction constants), trig_kernel_table.h (kernel table), explog_tables.h, atan2_table.h and hypot_table.h (changes every result)
	@$(ORACLE) fit > src/elementary/trig_tables.h.new && mv src/elementary/trig_tables.h.new src/elementary/trig_tables.h
	@$(ORACLE) fit-kernel > src/elementary/trig_kernel_table.h.new && mv src/elementary/trig_kernel_table.h.new src/elementary/trig_kernel_table.h
	@$(ORACLE) fit-explog > src/elementary/explog_tables.h.new && mv src/elementary/explog_tables.h.new src/elementary/explog_tables.h
	@$(ORACLE) fit-logbase > src/elementary/logbase_constants.h.new && mv src/elementary/logbase_constants.h.new src/elementary/logbase_constants.h
	@$(ORACLE) fit-atan2 > src/elementary/atan2_table.h.new && mv src/elementary/atan2_table.h.new src/elementary/atan2_table.h
	@$(ORACLE) fit-hypot > src/elementary/hypot_table.h.new && mv src/elementary/hypot_table.h.new src/elementary/hypot_table.h

oracle-selfcheck: ## Show that the generator of the exact functions' corpora fails on a planted defect in either statement of an answer (host; needs the oracle image)
	@tools/oracle/check-generator-plants.sh

oracle-corpus: ## Regenerate tests/corpus from the oracle (then make corpus-hash-update)
	@$(ORACLE) corpus --out $(CORPUS_DIR) --seed $(ORACLE_SEED)

####################################################################
# Symbols
####################################################################

check-symbols: $(APP_DIR)/$(TARGET) ## Fail if any exported symbol lacks the version namespace
ifeq ($(OS_NAME), Linux)
	@leaked=$$(nm -D --defined-only $(APP_DIR)/$(TARGET) \
		| awk '$$2 ~ /^[TDBR]$$/ {print $$3}' \
		| grep -v '^$(LIBVER_SYMBOL)_' | grep -v '^_' || true); \
	if [ -n "$$leaked" ]; then \
		printf '### Exported symbols missing the $(LIBVER_SYMBOL)_ namespace ###\n%s\n' "$$leaked" >&2; \
		exit 1; \
	fi
	@unexported=$$(find include -name '*.h' -exec awk '/^#if DOXYGEN/{d=1} d==0 && /^[a-z_][A-Za-z0-9_ ]*\**[[:space:]]*gmath_[a-z0-9_]+[[:space:]]*\(/{print FILENAME": "$$0} /^#endif/{d=0}' {} + \
		| grep -vE 'typedef|static inline' || true); \
	if [ -n "$$unexported" ]; then \
		printf '### Public declarations without GMATH_API ###\n%s\n' "$$unexported" >&2; \
		exit 1; \
	fi
	@split=$$(nm -D --undefined-only $(APP_DIR)/$(TARGET) \
		| awk '{print $$2}' | grep '^$(LIBVER_SYMBOL)_' || true); \
	if [ -n "$$split" ]; then \
		printf '### Renamed but undefined - a split symbol ###\n%s\n' "$$split" >&2; \
		exit 1; \
	fi
	@nomacros=$$(find include src -name '*.h' \
		! -name 'libver.h' ! -name 'libver_gen.h' ! -name 'namespace.h' ! -name 'macros.h' \
		-exec grep -L '#include <ghoti.io/$(PROJECT)/macros.h>' {} + || true); \
	if [ -n "$$nomacros" ]; then \
		printf '### Headers that do not include macros.h ###\n%s\n' "$$nomacros" >&2; \
		exit 1; \
	fi
	@badguards=$$(find include src -name '*.h' -exec awk 'FNR==1{d=0} !d && /^#ifndef/{print $$2; d=1}' {} + \
		| awk '$$1 !~ /^GHOTI_IO_GMATH_/ {print $$1}' || true); \
	if [ -n "$$badguards" ]; then \
		printf '### Include guards with the wrong prefix ###\n%s\n' "$$badguards" >&2; \
		exit 1; \
	fi
	@dupguards=$$(find include src -name '*.h' -exec awk 'FNR==1{d=0} !d && /^#ifndef/{print $$2; d=1}' {} + \
		| sort | uniq -d || true); \
	if [ -n "$$dupguards" ]; then \
		printf '### Headers sharing an include guard ###\n%s\n' "$$dupguards" >&2; \
		exit 1; \
	fi
	@printf 'Every exported symbol carries the %s_ namespace.\n' "$(LIBVER_SYMBOL)"
else
	@printf 'check-symbols: skipped (Linux only)\n'
endif

# The programs are a target beside the gates, not the recipe of `test`: make does not run the recipe of a target one of
# whose prerequisites failed, with -k either, so one failing gate used to leave every test program unrun. With `make -k
# test` the programs now run whatever a gate does, and `test` fails if either does. .WAIT keeps them after the gates under
# -j; a make older than 4.4 takes it for the empty target it is here.
.PHONY: run-tests .WAIT
.WAIT:

test: $(APP_DIR)/$(TARGET) $(TEST_EXECUTABLES) $(TEST_GATES) .WAIT run-tests ## Build and run the tests

run-tests: $(APP_DIR)/$(TARGET) $(TEST_EXECUTABLES)
	@failed=""; \
	for test_exe in $(TEST_EXECUTABLES); do \
		test_name=$$(basename $$test_exe $(EXE_EXTENSION)); \
		printf '\n### Running %s ###\n\n' "$$test_name"; \
		LD_LIBRARY_PATH="$(TEST_LD_PATH)" $$test_exe --gtest_brief=1 || failed="$$failed $$test_name"; \
	done; \
	if [ -n "$$failed" ]; then printf '\n### Failing suites:%s ###\n' "$$failed" >&2; exit 1; fi

test-quiet: $(APP_DIR)/$(TARGET) $(TEST_EXECUTABLES) ## Run tests, one line per suite
	@total_tests=0; total_passed=0; total_failed=0; total_time=0; failed_suites=""; any_failed=0; \
	printf '\n%-30s %8s %10s %s\n' "Test Suite" "Tests" "Time" "Status"; \
	for test_exe in $(TEST_EXECUTABLES); do \
		test_name=$$(basename $$test_exe $(EXE_EXTENSION)); \
		output=$$(LD_LIBRARY_PATH="$(TEST_LD_PATH)" $$test_exe --gtest_brief=1 2>&1); \
		exit_code=$$?; \
		num_tests=$$(echo "$$output" | grep -oP '\[\s*=+\s*\]\s*\K\d+(?=\s+tests?)' | head -1); \
		time_ms=$$(echo "$$output" | grep -oP '\(\K\d+(?=\s*ms\s*total\))' | head -1); \
		[ -z "$$num_tests" ] && num_tests=0; \
		[ -z "$$time_ms" ] && time_ms=0; \
		total_tests=$$((total_tests + num_tests)); \
		total_time=$$((total_time + time_ms)); \
		if [ $$exit_code -eq 0 ]; then \
			total_passed=$$((total_passed + num_tests)); \
			printf '%-30s %8d %8dms PASS\n' "$$test_name" "$$num_tests" "$$time_ms"; \
		else \
			any_failed=1; \
			failures=$$(echo "$$output" | grep -oP '\[\s*FAILED\s*\]\s*\K\d+' | head -1); \
			[ -z "$$failures" ] && failures=$$num_tests; \
			[ "$$failures" -eq 0 ] && failures=1; \
			total_failed=$$((total_failed + failures)); \
			total_passed=$$((total_passed + num_tests - failures)); \
			printf '%-30s %8d %8dms FAIL (exit %d)\n' "$$test_name" "$$num_tests" "$$time_ms" "$$exit_code"; \
			failed_suites="$$failed_suites\n=== $$test_name FAILURES ===\n$$output\n"; \
		fi; \
	done; \
	if [ $$any_failed -eq 0 ]; then \
		printf '%-30s %8d %6dms PASS\n\n' "TOTAL" "$$total_tests" "$$total_time"; \
	else \
		printf '%-30s %8d %6dms FAIL (%d failed)\n' "TOTAL" "$$total_tests" "$$total_time" "$$total_failed"; \
		printf '%s\n' "$$failed_suites"; \
		exit 1; \
	fi

test-valgrind: $(APP_DIR)/$(TARGET) $(TEST_EXECUTABLES) ## Run the tests under Valgrind
ifeq ($(OS_NAME), Linux)
	@for test_exe in $(TEST_EXECUTABLES); do \
		printf '\n### Valgrind %s ###\n\n' "$$(basename $$test_exe)"; \
		LD_LIBRARY_PATH="$(TEST_LD_PATH)" valgrind $(VALGRIND_FLAGS) $$test_exe --gtest_brief=1 || exit 1; \
	done
else
	@printf 'Valgrind is only available on Linux\n' >&2; exit 1
endif

test-valgrind-quiet: $(APP_DIR)/$(TARGET) $(TEST_EXECUTABLES) ## Valgrind, one line per suite
ifeq ($(OS_NAME), Linux)
	@total_tests=0; total_failed=0; total_time=0; failed_suites=""; \
	printf '\n%-30s %8s %10s %s\n' "Test Suite (Valgrind)" "Tests" "Time" "Status"; \
	for test_exe in $(TEST_EXECUTABLES); do \
		test_name=$$(basename $$test_exe $(EXE_EXTENSION)); \
		output=$$(LD_LIBRARY_PATH="$(TEST_LD_PATH)" valgrind $(VALGRIND_FLAGS) $$test_exe --gtest_brief=1 2>&1); \
		exit_code=$$?; \
		num_tests=$$(echo "$$output" | grep -oP '\[\s*=+\s*\]\s*\K\d+(?=\s+tests?)' | head -1); \
		time_ms=$$(echo "$$output" | grep -oP '\(\K\d+(?=\s*ms\s*total\))' | head -1); \
		[ -z "$$num_tests" ] && num_tests=0; \
		[ -z "$$time_ms" ] && time_ms=0; \
		total_tests=$$((total_tests + num_tests)); \
		total_time=$$((total_time + time_ms)); \
		has_leak=$$(echo "$$output" | grep -c "are definitely lost\|are indirectly lost\|are possibly lost" || true); \
		if [ $$exit_code -eq 0 ] && [ $$has_leak -eq 0 ]; then \
			printf '%-30s %8d %8dms PASS\n' "$$test_name" "$$num_tests" "$$time_ms"; \
		else \
			total_failed=$$((total_failed + 1)); \
			printf '%-30s %8d %8dms FAIL\n' "$$test_name" "$$num_tests" "$$time_ms"; \
			failed_suites="$$failed_suites\n=== $$test_name ===\n$$output\n"; \
		fi; \
	done; \
	if [ $$total_failed -eq 0 ]; then \
		printf '%-30s %8d %6dms PASS\n\n' "TOTAL" "$$total_tests" "$$total_time"; \
	else \
		printf '%-30s %8d %6dms FAIL (%d suites)\n' "TOTAL" "$$total_tests" "$$total_time" "$$total_failed"; \
		printf '%s\n' "$$failed_suites"; \
		exit 1; \
	fi
else
	@printf 'Valgrind is only available on Linux\n' >&2; exit 1
endif

####################################################################
# ASan + UBSan, in their own tree
####################################################################

UBSAN_CHECKS := undefined,float-cast-overflow
ASAN_UBSAN_FLAGS := -fsanitize=address,$(UBSAN_CHECKS) -fno-sanitize-recover=$(UBSAN_CHECKS) -fno-omit-frame-pointer -g -O1
COV_BUILD_DIR := ./build/$(BUILD)-cov
ASAN_BUILD_DIR := ./build/$(BUILD)-asan
ASAN_OBJ_DIR := $(ASAN_BUILD_DIR)/objects
ASAN_FLAGS_STAMP := $(ASAN_OBJ_DIR)/.flags
ASAN_APP_DIR := $(ASAN_BUILD_DIR)/apps
ASAN_LIBOBJECTS := $(patsubst src/%.c,$(ASAN_OBJ_DIR)/%.o,$(SOURCES))
ASAN_DEPFILES := $(ASAN_LIBOBJECTS:.o=.d) \
	$(foreach pair,$(TEST_PAIRS),$(ASAN_OBJ_DIR)/tests/$(basename $(notdir $(word 1,$(subst |, ,$(pair))))).d)
-include $(ASAN_DEPFILES)
ASAN_ARCHIVE := $(ASAN_APP_DIR)/$(STATIC_TARGET)
ASAN_SELF_LIBRARY := -Wl,--whole-archive $(ASAN_ARCHIVE) -Wl,--no-whole-archive $(DEP_LIBS)
ASAN_CFLAGS := $(CFLAGS) $(ASAN_UBSAN_FLAGS) -DGMATH_BUILD
ASAN_CXXFLAGS := $(CXXFLAGS) $(ASAN_UBSAN_FLAGS)
ASAN_LDFLAGS := $(TEST_LINK_FLAGS) $(ASAN_UBSAN_FLAGS)
ifeq ($(UNAME_S), Linux)
	ASAN_CFLAGS += -fPIC
endif

$(ASAN_OBJ_DIR)/%.o: src/%.c $(ASAN_FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(ASAN_CFLAGS) $(INCLUDE) -c $< -MMD -MP -MF $(@:.o=.d) -o $@

$(ASAN_ARCHIVE): $(ASAN_LIBOBJECTS)
	@mkdir -p $(@D)
	@rm -f $@
	ar rcs $@ $^

$(ASAN_OBJ_DIR)/tests/%.o: tests/%.cpp $(ASAN_FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CXX) $(ASAN_CXXFLAGS) $(INCLUDE) -Itests -c $< -MMD -MP -MF $(@:.o=.d) -o $@

$(ASAN_OBJ_DIR)/tests/%.o: tests/unit/%.cpp $(ASAN_FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CXX) $(ASAN_CXXFLAGS) $(INCLUDE) -Itests -c $< -MMD -MP -MF $(@:.o=.d) -o $@

define asan-test-executable-rule
ASAN_TEST_OBJ_$1 := $(ASAN_OBJ_DIR)/tests/$(basename $(notdir $1)).o

$(ASAN_APP_DIR)/$2$(EXE_EXTENSION): $$(ASAN_TEST_OBJ_$1) $(ASAN_ARCHIVE)
	@mkdir -p $$(@D)
	$(CXX) $(ASAN_CXXFLAGS) -o $$@ $$(ASAN_TEST_OBJ_$1) $(ASAN_LDFLAGS) $(ASAN_SELF_LIBRARY) $(DEP_LIBS) $(TESTFLAGS)
endef

$(foreach pair,$(TEST_PAIRS),\
	$(eval $(call asan-test-executable-rule,$(word 1,$(subst |, ,$(pair))),$(word 2,$(subst |, ,$(pair))))))

ASAN_TEST_EXECUTABLES := $(addprefix $(ASAN_APP_DIR)/,$(addsuffix $(EXE_EXTENSION),$(TEST_NAMES)))
ASAN_RUNTIME := $(shell $(CC) -print-file-name=libasan.so 2>/dev/null)

test-asan: $(ASAN_TEST_EXECUTABLES) ## Build with ASan+UBSan and run the tests
	@for test_exe in $(ASAN_TEST_EXECUTABLES); do \
		printf '\n### ASan+UBSan %s ###\n\n' "$$(basename $$test_exe)"; \
		LD_PRELOAD="$(ASAN_RUNTIME)$${LD_PRELOAD:+:$$LD_PRELOAD}" \
		LD_LIBRARY_PATH="$(ASAN_APP_DIR):$(LIB_INSTALL_PATH)/$(SUITE)$(if $(DEP_LIB_DIRS),:$(DEP_LIB_DIRS))" \
			$$test_exe --gtest_brief=1 || exit 1; \
	done
	@printf '\nASan+UBSan suite clean.\n'

# The ASan tree is built with its own flags (-O1 and the instrumentation), and
# with -Werror a warning that only those flags raise fails test-asan while
# `make test` passes; that goes unseen until someone runs test-asan, because
# nothing else builds the tree. So `make test` builds every ASan+UBSan test
# program, library objects and test objects and the link, without running
# them: running is test-asan's job. Linux only, where the sanitizer is part of
# the toolchain.
check-sanitizer-build: ## Fail if the ASan+UBSan test programs stop building
ifeq ($(OS_NAME), Linux)
check-sanitizer-build: $(ASAN_TEST_EXECUTABLES)
	@printf 'The ASan+UBSan test programs build.\n'
else
	@printf 'check-sanitizer-build: skipped (Linux only)\n'
endif

####################################################################
# Fuzzing: nothing here parses untrusted input yet
####################################################################

fuzz: ## Build and run every fuzzer
	@printf 'fuzz: no fuzzers in tests/fuzz, because nothing here parses untrusted\n'
	@printf '      input. A fuzz build added later must name -ffp-contract=off in its\n'
	@printf '      own FUZZ_CFLAGS and FUZZ_CXXFLAGS, which check-fp-contract then reads.\n'

fuzz-clean: ## Remove the fuzz build
	-@rm -rf $(BUILD_DIR)/fuzz

####################################################################
# Install
####################################################################

LDCONF_INSTALL_PATH ?= /etc/ld.so.conf.d
PC_REQUIRES := $(DEP_PCS)
PKGCONFIG_INSTALL_PATH ?= $(PC_INSTALL_PATH)

install: all ## Install the library
	@mkdir -p $(LIB_INSTALL_PATH)/$(SUITE)
ifeq ($(OS_NAME), Linux)
	@cp $(APP_DIR)/$(TARGET) $(LIB_INSTALL_PATH)/$(SUITE)/
	@ln -f -s $(TARGET) $(LIB_INSTALL_PATH)/$(SUITE)/$(SO_NAME)
	@ln -f -s $(SO_NAME) $(LIB_INSTALL_PATH)/$(SUITE)/$(BASE_NAME)
	@if [ -n "$(LDCONF_INSTALL_PATH)" ]; then mkdir -p $(LDCONF_INSTALL_PATH); fi
	@if [ -n "$(LDCONF_INSTALL_PATH)" ]; then echo "$(LIB_INSTALL_PATH)/$(SUITE)" > $(LDCONF_INSTALL_PATH)/$(SUITE)-$(PROJECT)$(BRANCH).conf; fi
endif
ifeq ($(OS_NAME), Windows)
	@mkdir -p $(BIN_INSTALL_PATH) $(LIB_INSTALL_PATH)/$(SUITE)
	@cp $(APP_DIR)/$(TARGET).a $(LIB_INSTALL_PATH)/$(SUITE)/
	@cp $(APP_DIR)/$(TARGET) $(BIN_INSTALL_PATH)/
endif
	@rm -rf $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH)
	@mkdir -p $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH)
	@if [ -d include/ghoti.io ]; then \
		cp -r include/ghoti.io $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH)/ ; \
	fi
	@if [ -d $(GEN_DIR)/ghoti.io ]; then \
		cp -r $(GEN_DIR)/ghoti.io $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH)/ ; \
	fi
	@mkdir -p $(PKGCONFIG_INSTALL_PATH)
	@cat pkgconfig/$(SUITE)-$(PROJECT).pc | sed 's/(SUITE)/$(SUITE)/g; s/(PROJECT)/$(PROJECT)/g; s/(BRANCH)/$(BRANCH)/g; s/(VERSION)/$(VERSION)/g; s|(PC_LIB_DIR)|$(PC_LIB_DIR)|g; s|(PC_INCLUDE_DIR)|$(PC_INCLUDE_DIR)|g; s|(REQUIRES)|$(PC_REQUIRES)|g' > $(PKGCONFIG_INSTALL_PATH)/$(SUITE)-$(PROJECT)$(BRANCH).pc
ifeq ($(OS_NAME), Linux)
	@if [ -n "$(LDCONF_INSTALL_PATH)" ]; then ldconfig >> /dev/null 2>&1; fi
endif
	@echo "Ghoti.io $(PROJECT)$(BRANCH) installed"

uninstall: ## Delete the installed files
ifeq ($(OS_NAME), Linux)
	@rm -f $(LIB_INSTALL_PATH)/$(SUITE)/$(BASE_NAME)*
	@rm -f $(LDCONF_INSTALL_PATH)/$(SUITE)-$(PROJECT)$(BRANCH).conf
endif
ifeq ($(OS_NAME), Windows)
	@rm -f $(LIB_INSTALL_PATH)/$(SUITE)/$(TARGET).a
	@rm -f $(BIN_INSTALL_PATH)/$(TARGET)
endif
	@rm -rf $(INCLUDE_INSTALL_PATH)/$(SUITE)/$(PROJECT)$(BRANCH)
	@rm -f $(PKGCONFIG_INSTALL_PATH)/$(SUITE)-$(PROJECT)$(BRANCH).pc
ifeq ($(OS_NAME), Linux)
	@if [ -n "$(LDCONF_INSTALL_PATH)" ]; then ldconfig >> /dev/null 2>&1; fi
endif
	@echo "Ghoti.io $(PROJECT)$(BRANCH) has been uninstalled"

debug: ## Build in DEBUG mode
	make all BUILD=debug

install-debug: ## Install the DEBUG library
	make install BUILD=debug

uninstall-debug: ## Uninstall the DEBUG library
	make uninstall BUILD=debug

test-debug: ## Run the tests in DEBUG mode
	make test BUILD=debug

test-valgrind-debug: ## Valgrind in DEBUG mode
	make test-valgrind BUILD=debug

watch-debug: ## Watch and rebuild in DEBUG mode
	make watch BUILD=debug

test-watch-debug: ## Watch and test in DEBUG mode
	make test-watch BUILD=debug

docs: ## Generate documentation under docs/
	doxygen

docs-pdf: docs ## Generate the PDF manual
	cd ./docs/latex/ && make
	mv -f ./docs/latex/refman.pdf ./docs/$(SUITE)-$(PROJECT)$(BRANCH)-docs.pdf

cloc: ## Count the lines of code used in the project
	cloc src include tests Makefile

coverage: ## Build instrumented, run the tests, and report line coverage
	@rm -rf $(COV_BUILD_DIR)/objects/*.gcda \
		$(COV_BUILD_DIR)/objects/*/*.gcda 2> /dev/null || true
	@status=0; \
	$(MAKE) --no-print-directory test TEST_GATES= \
		BUILD_DIR=$(COV_BUILD_DIR) \
		EXTRA_CFLAGS="--coverage -O0 -fprofile-update=atomic" \
		EXTRA_LDFLAGS="--coverage" > /dev/null || status=$$?; \
	if [ $$status -eq 0 ]; then \
		tools/coverage.sh $(COV_BUILD_DIR)/objects || status=$$?; \
	else \
		printf 'coverage: the instrumented test run failed; no report\n' >&2; \
	fi; \
	exit $$status

clean: ## Remove the build directories
	-@rm -rf ./build

help: ## Display this help
	@grep -E '^[ a-zA-Z_-]+:.*?## .*$$' Makefile | sort | sed 's/\([^:]*\):.*## \(.*\)/\1:\2/' | awk -F: '{printf "%-22s %s\n", $$1, $$2}'

####################################################################
# Flag stamps. At the end so they are not the default goal, and so the
# directories they name have already been assigned.
####################################################################

.PHONY: force-flags

$(FLAGS_STAMP): force-flags
	@mkdir -p $(@D)
	@printf '%s\n' '$(CC) $(CXX) $(LIB_CFLAGS) $(CFLAGS) $(CXXFLAGS) $(LDFLAGS) $(TEST_PLATFORM_LIBS) $(TEST_LINK_FLAGS) $(INCLUDE) $(SELF_LIBRARY) $(DEP_LIBS) $(AS_NEEDED) $(TESTFLAGS) $(TEST_LDFLAGS) $(OS_SPECIFIC_LIBRARY_NAME_FLAG)' > $@.new
	@cmp -s $@.new $@ 2>/dev/null && rm -f $@.new || mv -f $@.new $@

$(ASAN_FLAGS_STAMP): force-flags
	@mkdir -p $(@D)
	@printf '%s\n' '$(CC) $(CXX) $(ASAN_CFLAGS) $(ASAN_CXXFLAGS) $(ASAN_LDFLAGS) $(INCLUDE) $(ASAN_SELF_LIBRARY) $(DEP_LIBS) $(TESTFLAGS)' > $@.new
	@cmp -s $@.new $@ 2>/dev/null && rm -f $@.new || mv -f $@.new $@

# Exact integral/fractional split; default checks do not require an oracle image.
FRACTION_SPLIT_PROBE := $(APP_DIR)/tools/probe-fraction-split$(EXE_EXTENSION)
$(FRACTION_SPLIT_PROBE): tools/probe-fraction-split.c tests/fraction_split_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-fraction-split check-planted-fraction-split oracle-fraction-split
check-fraction-split: $(FRACTION_SPLIT_PROBE)
	@python3 tools/check-fraction-split.py $(CORPUS_DIR)
	@python3 tools/check-split-controls.py $(FRACTION_SPLIT_PROBE) --corpus $(CORPUS_DIR)
check-planted-fraction-split: $(OBJ_DIR)/tests/test_fraction_split.o $(LIBOBJECTS) $(FRACTION_SPLIT_PROBE)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' PLANT_CXX='$(CXX)' \
	 PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_fraction_split.o' PLANT_WORK='$(BUILD_DIR)/planted-fraction-split' \
	 python3 tools/check-planted-fraction-split.py
oracle-fraction-split:
	@$(ORACLE) fraction_split --out $(CORPUS_DIR) --seed 20261027 --count 2000
FRACTION_SPLIT_BENCH := $(APP_DIR)/tools/bench-fraction-split$(EXE_EXTENSION)
$(FRACTION_SPLIT_BENCH): tools/bench-fraction-split.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-fraction-split
bench-fraction-split: $(FRACTION_SPLIT_BENCH)
	@$(FRACTION_SPLIT_BENCH)

.PHONY: check-fraction-split-oracle
check-fraction-split-oracle: $(FRACTION_SPLIT_PROBE)
	@rc=0; seed=$$(python3 -c 'import secrets;print(secrets.randbits(63))'); \
	 $(ORACLE) fresh-fraction_split --out $(BUILD_DIR)/oracle-fraction-split --seed $$seed --count 2000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) fraction_split --out $(BUILD_DIR)/split-committed --seed 20261027 --count 2000 && \
	   for f in modf-special.corpus modff-special.corpus modf_fraction.corpus modf_integral.corpus modff_fraction.corpus modff_integral.corpus fraction_split-special.hash; do \
	     cmp tests/corpus/$$f $(BUILD_DIR)/split-committed/$$f || exit 1; \
	   done && python3 tools/check-split-controls.py $(FRACTION_SPLIT_PROBE) --fresh $(BUILD_DIR)/oracle-fraction-split --seed $$seed --count 2000; \
	 elif [ $$rc -eq 3 ]; then echo 'split oracle: SKIPPED optional pinned regeneration/fresh'; else exit $$rc; fi

# Exact floating exponent values; raw state validation is standalone C17.
EXPONENT_VALUE_PROBE := $(APP_DIR)/tools/probe-exponent-value$(EXE_EXTENSION)
$(EXPONENT_VALUE_PROBE): tools/probe-exponent-value.c tests/exponent_value_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-exponent-value oracle-exponent-value
check-exponent-value: $(EXPONENT_VALUE_PROBE)
	@python3 tools/check-exponent-value.py $(CORPUS_DIR)
	@python3 tools/check-exponent-controls.py $(EXPONENT_VALUE_PROBE) --corpus $(CORPUS_DIR)
oracle-exponent-value:
	@$(ORACLE) exponent_value --out $(CORPUS_DIR) --seed 20261027 --count 2000
.PHONY: check-planted-exponent-value check-exponent-value-oracle
check-planted-exponent-value: $(OBJ_DIR)/tests/test_exponent_value.o $(LIBOBJECTS) $(EXPONENT_VALUE_PROBE)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_exponent_value.o' PLANT_WORK='$(BUILD_DIR)/planted-exponent-value' \
	 python3 tools/check-planted-exponent-value.py
check-exponent-value-oracle: $(EXPONENT_VALUE_PROBE) $(HASH_PROBE)
	@rc=0; seed=$$(python3 -c 'import secrets;print(secrets.randbits(63))'); \
	 $(ORACLE) fresh-exponent_value --out $(BUILD_DIR)/oracle-exponent-value --seed $$seed --count 2000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) exponent_value --out $(BUILD_DIR)/exponent-committed --seed 20261027 --count 2000 && \
	   for f in logb-special.corpus logbf-special.corpus logb.corpus logbf.corpus exponent_value-special.hash; do \
	     cmp tests/corpus/$$f $(BUILD_DIR)/exponent-committed/$$f || exit 1; \
	   done && python3 tools/check-exponent-controls.py $(EXPONENT_VALUE_PROBE) --fresh $(BUILD_DIR)/oracle-exponent-value --seed $$seed --count 2000 --numeric-probe $(HASH_PROBE); \
	 elif [ $$rc -eq 3 ]; then echo 'exponent oracle: SKIPPED optional pinned regeneration/fresh'; else exit $$rc; fi
EXPONENT_VALUE_BENCH := $(APP_DIR)/tools/bench-exponent-value$(EXE_EXTENSION)
$(EXPONENT_VALUE_BENCH): tools/bench-exponent-value.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-exponent-value
bench-exponent-value: $(EXPONENT_VALUE_BENCH)
	@$(EXPONENT_VALUE_BENCH)

# Optional actual-prior object-backed exponent comparisons; ordinary gates do
# not need Git or a prior object. Force relinking for configuration changes.
EXPONENT_REFERENCE_OBJECT ?=
EXPONENT_REFERENCE_METADATA ?= $(if $(strip $(EXPONENT_REFERENCE_OBJECT)),$(EXPONENT_REFERENCE_OBJECT).json)
.PHONY: exponent-reference-force
exponent-reference-force:
EXPONENT_DOMAIN_COMPARE := $(APP_DIR)/tools/compare-exponent-domain$(EXE_EXTENSION)
EXPONENT_REFERENCE_PROBE := $(APP_DIR)/tools/probe-exponent-prior$(EXE_EXTENSION)
EXPONENT_REFERENCE_BENCH := $(APP_DIR)/tools/bench-exponent-prior$(EXE_EXTENSION)
$(EXPONENT_DOMAIN_COMPARE): tools/compare-exponent-domain.c tests/exponent_value_domain.h tests/exponent_value_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(EXPONENT_REFERENCE_OBJECT) $(EXPONENT_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) exponent-reference-force
	@test -n "$(EXPONENT_REFERENCE_OBJECT)" || { echo 'exponent comparison requires an actual EXPONENT_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(EXPONENT_REFERENCE_OBJECT)" "$(EXPONENT_REFERENCE_METADATA)" --family exponent --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_LOGB_REFERENCE=gmath_exponent_prior_logb -DGMATH_LOGBF_REFERENCE=gmath_exponent_prior_logbf -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(EXPONENT_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
$(EXPONENT_REFERENCE_PROBE): tools/probe-exponent-value.c tests/exponent_value_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(EXPONENT_REFERENCE_OBJECT) $(EXPONENT_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) exponent-reference-force
	@test -n "$(EXPONENT_REFERENCE_OBJECT)" || { echo 'exponent probe requires EXPONENT_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(EXPONENT_REFERENCE_OBJECT)" "$(EXPONENT_REFERENCE_METADATA)" --family exponent --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_LOGB_REFERENCE=gmath_exponent_prior_logb -DGMATH_LOGBF_REFERENCE=gmath_exponent_prior_logbf -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(EXPONENT_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
$(EXPONENT_REFERENCE_BENCH): tools/bench-exponent-value.c $(APP_DIR)/$(STATIC_TARGET) $(EXPONENT_REFERENCE_OBJECT) $(EXPONENT_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) exponent-reference-force
	@test -n "$(EXPONENT_REFERENCE_OBJECT)" || { echo 'exponent benchmark requires EXPONENT_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(EXPONENT_REFERENCE_OBJECT)" "$(EXPONENT_REFERENCE_METADATA)" --family exponent --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_LOGB_BASELINE=gmath_exponent_prior_logb -DGMATH_LOGBF_BASELINE=gmath_exponent_prior_logbf -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(EXPONENT_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
.PHONY: check-exponent-prior bench-exponent-prior
check-exponent-prior: $(EXPONENT_DOMAIN_COMPARE) $(EXPONENT_REFERENCE_PROBE)
	@python3 tools/check-exponent-domain.py $(EXPONENT_DOMAIN_COMPARE) --baseline-metadata "$(EXPONENT_REFERENCE_METADATA)"
	@$(EXPONENT_REFERENCE_PROBE) "$(CORPUS_DIR)" > $(BUILD_DIR)/exponent-prior.actual
	@sed 's/ from .*//' $(BUILD_DIR)/exponent-prior.actual > $(BUILD_DIR)/exponent-prior.normalized
	@cmp $(CORPUS_DIR)/exponent_value-special.hash $(BUILD_DIR)/exponent-prior.normalized
bench-exponent-prior: $(EXPONENT_REFERENCE_BENCH)
	@$(EXPONENT_REFERENCE_BENCH)

.PHONY: check-exponent-domain-driver
check-exponent-domain-driver:
	@python3 tools/check-exponent-domain.py --calibrate
.PHONY: check-exponent-native-controls
check-exponent-native-controls: $(APP_DIR)/$(STATIC_TARGET) $(EXPONENT_REFERENCE_OBJECT) $(EXPONENT_REFERENCE_METADATA)
	@NATIVE_CC='$(CC)' NATIVE_CFLAGS='$(CFLAGS) $(INCLUDE)' NATIVE_LIB_CFLAGS='$(LIB_CFLAGS) $(INCLUDE)' \
	 NATIVE_LDFLAGS='$(TEST_LINK_FLAGS)' NATIVE_LIBRARY='$(APP_DIR)/$(STATIC_TARGET)' \
	 NATIVE_REFERENCE='$(EXPONENT_REFERENCE_OBJECT)' NATIVE_METADATA='$(EXPONENT_REFERENCE_METADATA)' \
	 NATIVE_CORPUS='$(CORPUS_DIR)' NATIVE_WORK='$(BUILD_DIR)/exponent-native-controls' python3 tools/check-exponent-native-controls.py

# Native-long exponent scaling, independent raw width/state references.
LONG_SCALE_PROBE := $(APP_DIR)/tools/probe-long-scale$(EXE_EXTENSION)
$(LONG_SCALE_PROBE): tools/probe-long-scale.c tests/long_scale_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-long-scale check-planted-long-scale oracle-long-scale check-long-scale-oracle
check-long-scale: $(LONG_SCALE_PROBE)
	@python3 tools/check-long-scale.py $(CORPUS_DIR)
	@longbits=$$($(CC) $(CFLAGS) -dM -E -x c /dev/null | awk '$$2=="__SIZEOF_LONG__"{print $$3*8}'); \
	 python3 tools/check-long-scale-output.py $(LONG_SCALE_PROBE) --corpus $(CORPUS_DIR) --long-bits "$$longbits"
oracle-long-scale:
	@$(ORACLE) long_scale --out $(CORPUS_DIR) --seed 20261028 --count 1000
check-long-scale-oracle: $(LONG_SCALE_PROBE) $(HASH_PROBE)
	@rc=0; seed=$$(python3 -c 'import secrets;print(secrets.randbits(63))'); \
	 $(ORACLE) fresh-long_scale --out $(BUILD_DIR)/oracle-long-scale --seed $$seed --count 1000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) long_scale --out $(BUILD_DIR)/longscale-committed --seed 20261028 --count 1000 && \
	   for f in scalbln-special.corpus scalblnf-special.corpus scalbln.corpus scalblnf.corpus long_scale-special.hash; do \
	     cmp tests/corpus/$$f $(BUILD_DIR)/longscale-committed/$$f || exit 1; \
	   done && longbits=$$($(CC) $(CFLAGS) -dM -E -x c /dev/null | awk '$$2=="__SIZEOF_LONG__"{print $$3*8}') && \
	   python3 tools/check-long-scale-output.py $(LONG_SCALE_PROBE) --fresh $(BUILD_DIR)/oracle-long-scale --seed $$seed --count 1000 --long-bits "$$longbits" --numeric-probe $(HASH_PROBE); \
	 elif [ $$rc -eq 3 ]; then echo 'long scale oracle: SKIPPED optional pinned regeneration/fresh'; else exit $$rc; fi
	@longbits=$$($(CC) $(CFLAGS) -dM -E -x c /dev/null | awk '$$2=="__SIZEOF_LONG__"{print $$3*8}'); \
	 python3 tools/check-long-scale-oracle.py --work $(BUILD_DIR)/longscale-oracle-controls --probe $(LONG_SCALE_PROBE) --numeric-probe $(HASH_PROBE) --long-bits "$$longbits"
check-planted-long-scale: $(OBJ_DIR)/tests/test_long_scale.o $(LIBOBJECTS) $(LONG_SCALE_PROBE)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_RAW_LDFLAGS='$(TEST_LINK_FLAGS)' PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_long_scale.o' PLANT_WORK='$(BUILD_DIR)/planted-long-scale' \
	 python3 tools/check-planted-long-scale.py
LONG_SCALE_BENCH := $(APP_DIR)/tools/bench-long-scale$(EXE_EXTENSION)
$(LONG_SCALE_BENCH): tools/bench-long-scale.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-long-scale
bench-long-scale: $(LONG_SCALE_BENCH)
	@$(LONG_SCALE_BENCH)

# Float cube-root wrapper and independently cube-certified references.
CBRTF_PROBE := $(APP_DIR)/tools/probe-cbrtf$(EXE_EXTENSION)
$(CBRTF_PROBE): tools/probe-cbrtf.c tests/cbrtf_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-cbrtf check-cbrtf-oracle check-planted-cbrtf
check-cbrtf: $(CBRTF_PROBE)
	@python3 tools/check-cbrtf.py --probe $(CBRTF_PROBE) --corpus $(CORPUS_DIR) --controls
check-cbrtf-oracle: check-cbrtf $(CBRTF_PROBE) $(APP_DIR)/testCbrtf$(EXE_EXTENSION)
	@LD_LIBRARY_PATH="$(TEST_LD_PATH)" $(APP_DIR)/testCbrtf$(EXE_EXTENSION) --gtest_brief=1
	@rc=0; seed=$${GMATH_ORACLE_SEED:-$$(python3 -c 'import secrets;print(secrets.randbits(63))')}; \
	 echo "cbrtf fresh seed $$seed count 1000"; \
	 $(ORACLE) fresh-cbrtf --out $(BUILD_DIR)/oracle-cbrtf --seed $$seed --count 1000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) cbrtf --out $(BUILD_DIR)/cbrtf-committed --seed 20261028 --count 1000 && \
	   cmp tests/corpus/cbrtf.corpus $(BUILD_DIR)/cbrtf-committed/cbrtf.corpus && \
	   cmp tests/corpus/cbrtf-special.corpus $(BUILD_DIR)/cbrtf-committed/cbrtf-special.corpus && \
	   python3 tools/check-cbrtf.py --fresh --seed $$seed --count 1000 --probe $(CBRTF_PROBE) --corpus $(BUILD_DIR)/oracle-cbrtf --unit $(APP_DIR)/testCbrtf$(EXE_EXTENSION); \
	 elif [ $$rc -eq 3 ]; then echo 'cbrtf oracle: SKIPPED optional pinned generation'; else exit $$rc; fi
	@python3 tools/check-cbrtf-oracle.py --work $(BUILD_DIR)/cbrtf-oracle-controls --probe $(CBRTF_PROBE)
check-planted-cbrtf: $(APP_DIR)/$(STATIC_TARGET) $(OBJ_DIR)/tests/test_cbrtf.o $(CBRTF_PROBE)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_RAW_LDFLAGS='$(TEST_LINK_FLAGS)' PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_cbrtf.o' \
	 PLANT_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' PLANT_WORK='$(BUILD_DIR)/planted-cbrtf' \
	 python3 tools/check-planted-cbrtf.py
CBRTF_BENCH := $(APP_DIR)/tools/bench-cbrtf$(EXE_EXTENSION)
$(CBRTF_BENCH): tools/bench-cbrtf.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-cbrtf
bench-cbrtf: $(CBRTF_BENCH)
	@$(CBRTF_BENCH)

# Source-linked all-mode bound and compatibility controller accounting.
.PHONY: check-cbrtf-fast-budget check-cbrtf-compat-driver
check-cbrtf-fast-budget:
	@python3 tools/oracle/check_cbrtf_fast_budget.py
	@python3 tools/check-cbrtf-fast-budget.py
check-cbrtf-compat-driver:
	@python3 tools/check-cbrtf-compat.py --calibrate

# Actual-prior comparisons are optional; default gates need no Git/prior object.
CBRTF_REFERENCE_OBJECT ?=
CBRTF_REFERENCE_METADATA ?= $(if $(strip $(CBRTF_REFERENCE_OBJECT)),$(CBRTF_REFERENCE_OBJECT).json)
.PHONY: cbrtf-reference-force
cbrtf-reference-force:
CBRTF_COMPARE := $(APP_DIR)/tools/compare-cbrtf$(EXE_EXTENSION)
CBRTF_REFERENCE_PROBE := $(APP_DIR)/tools/probe-cbrtf-prior$(EXE_EXTENSION)
CBRTF_REFERENCE_BENCH := $(APP_DIR)/tools/bench-cbrtf-prior$(EXE_EXTENSION)
$(CBRTF_COMPARE): tools/compare-cbrtf.c $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(CBRTF_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) cbrtf-reference-force
	@test -n "$(CBRTF_REFERENCE_OBJECT)" || { echo 'cbrtf comparison requires an actual CBRTF_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(CBRTF_REFERENCE_OBJECT)" "$(CBRTF_REFERENCE_METADATA)" --family cbrtf --expected-revision 412417c7a0edc5b0066296e578400dd21d4685e4 --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_CBRTF_REFERENCE=gmath_cbrtf_prior -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
$(CBRTF_REFERENCE_PROBE): tools/probe-cbrtf.c tests/cbrtf_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(CBRTF_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) cbrtf-reference-force
	@test -n "$(CBRTF_REFERENCE_OBJECT)" || { echo 'cbrtf probe requires CBRTF_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(CBRTF_REFERENCE_OBJECT)" "$(CBRTF_REFERENCE_METADATA)" --family cbrtf --expected-revision 412417c7a0edc5b0066296e578400dd21d4685e4 --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_CBRTF_REFERENCE=gmath_cbrtf_prior -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
$(CBRTF_REFERENCE_BENCH): tools/bench-cbrtf.c $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(CBRTF_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) cbrtf-reference-force
	@test -n "$(CBRTF_REFERENCE_OBJECT)" || { echo 'cbrtf benchmark requires CBRTF_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(CBRTF_REFERENCE_OBJECT)" "$(CBRTF_REFERENCE_METADATA)" --family cbrtf --expected-revision 412417c7a0edc5b0066296e578400dd21d4685e4 --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_CBRTF_BASELINE=gmath_cbrtf_prior -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
.PHONY: check-cbrtf-prior bench-cbrtf-prior
check-cbrtf-prior: $(CBRTF_COMPARE) $(CBRTF_REFERENCE_PROBE)
	@python3 tools/check-cbrtf-compat.py $(CBRTF_COMPARE) --baseline-metadata "$(CBRTF_REFERENCE_METADATA)"
	@$(CBRTF_REFERENCE_PROBE) $(CORPUS_DIR)
bench-cbrtf-prior: $(CBRTF_REFERENCE_BENCH)
	@$(CBRTF_REFERENCE_BENCH)

.PHONY: check-cbrtf-native-controls
check-cbrtf-native-controls: $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(CBRTF_REFERENCE_METADATA)
	@test -n "$(CBRTF_REFERENCE_OBJECT)" || { echo 'native controls require CBRTF_REFERENCE_OBJECT' >&2; exit 1; }
	@NATIVE_CC='$(CC)' NATIVE_CXX='$(CXX) $(CXXFLAGS)' NATIVE_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 NATIVE_LIB_CFLAGS='$(LIB_CFLAGS) $(INCLUDE)' NATIVE_INCLUDE='$(INCLUDE)' NATIVE_LDFLAGS='$(TEST_LINK_FLAGS)' \
	 NATIVE_LIBRARY='$(APP_DIR)/$(STATIC_TARGET)' NATIVE_REFERENCE='$(CBRTF_REFERENCE_OBJECT)' NATIVE_METADATA='$(CBRTF_REFERENCE_METADATA)' \
	 NATIVE_CORPUS='$(CORPUS_DIR)' NATIVE_WORK='$(BUILD_DIR)/cbrtf-native-controls' python3 tools/check-cbrtf-native-controls.py

NM ?= nm
OBJCOPY ?= objcopy
CBRTF_BASELINE_DIR ?= $(BUILD_DIR)/cbrtf-baseline
.PHONY: build-cbrtf-baseline
build-cbrtf-baseline: $(FLAGS_STAMP) | $(LIBVER_GEN)
	@python3 tools/build-cbrtf-baseline.py --out "$(CBRTF_BASELINE_DIR)" --cc='$(CC)' --flags='$(LIB_CFLAGS) $(INCLUDE)' --nm='$(if $(strip $(NM)),$(NM),nm)' --objcopy='$(if $(strip $(OBJCOPY)),$(OBJCOPY),objcopy)'

CBRTF_BOUNDARY_PROBE := $(APP_DIR)/tools/probe-cbrtf-boundaries$(EXE_EXTENSION)
$(CBRTF_BOUNDARY_PROBE): tools/probe-cbrtf-boundaries.c tests/cbrtf_probe.h src/elementary/float_cbrt.c src/elementary/cbrt_table.h src/elementary/elem_common.h $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(CBRTF_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) cbrtf-reference-force
	@test -n "$(CBRTF_REFERENCE_OBJECT)" || { echo 'boundary probe requires CBRTF_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(CBRTF_REFERENCE_OBJECT)" "$(CBRTF_REFERENCE_METADATA)" --family cbrtf --expected-revision 412417c7a0edc5b0066296e578400dd21d4685e4 --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_CBRTF_REFERENCE=gmath_cbrtf_prior -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(CBRTF_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
.PHONY: check-cbrtf-boundaries
check-cbrtf-boundaries: $(CBRTF_BOUNDARY_PROBE)
	@$(CBRTF_BOUNDARY_PROBE)

# Exact IEEE remainder and signed seven-bit quotient fragments.
IEEE_REMAINDER_PROBE := $(APP_DIR)/tools/probe-ieee-remainder$(EXE_EXTENSION)
$(IEEE_REMAINDER_PROBE): tools/probe-ieee-remainder.c tests/ieee_remainder_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-ieee-remainder check-planted-ieee-remainder
check-ieee-remainder: $(IEEE_REMAINDER_PROBE) $(APP_DIR)/testIeee_remainder$(EXE_EXTENSION) $(HASH_PROBE)
	@python3 tools/check-ieee-remainder.py --probe $(IEEE_REMAINDER_PROBE) --corpus $(CORPUS_DIR) --unit $(APP_DIR)/testIeee_remainder$(EXE_EXTENSION) --controls
	@python3 tools/check-ieee-remainder-numeric.py --probe $(HASH_PROBE) --corpus $(CORPUS_DIR) --controls
check-planted-ieee-remainder: $(APP_DIR)/$(STATIC_TARGET) $(OBJ_DIR)/tests/test_ieee_remainder.o $(IEEE_REMAINDER_PROBE)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_RAW_LDFLAGS='$(TEST_LINK_FLAGS)' PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_ieee_remainder.o' \
	 PLANT_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' PLANT_WORK='$(BUILD_DIR)/planted-ieee-remainder' \
	 python3 tools/check-planted-ieee-remainder.py
.PHONY: check-ieee-remainder-reference-controls
check-ieee-remainder-reference-controls:
	@python3 tools/check-ieee-remainder-reference-controls.py
.PHONY: oracle-ieee-remainder check-ieee-remainder-oracle
oracle-ieee-remainder:
	@$(ORACLE) ieee_remainder --out $(CORPUS_DIR) --seed 20261028 --count 1000
check-ieee-remainder-oracle: $(IEEE_REMAINDER_PROBE) $(APP_DIR)/testIeee_remainder$(EXE_EXTENSION) $(HASH_PROBE)
	@rc=0; seed=$${GMATH_ORACLE_SEED:-$$(python3 -c 'import secrets;print(secrets.randbits(63))')}; \
	 echo "IEEE remainder fresh seed $$seed count 1000"; \
	 $(ORACLE) fresh-ieee_remainder --out $(BUILD_DIR)/oracle-ieee-remainder --seed $$seed --count 1000 || rc=$$?; \
	 if [ $$rc -eq 0 ]; then \
	   $(ORACLE) ieee_remainder --out $(BUILD_DIR)/ieee-remainder-committed --seed 20261028 --count 1000 && \
	   for f in remainder-special.corpus remainderf-special.corpus remainder.corpus remainderf.corpus remainder_quotient.corpus remainderf_quotient.corpus ieee_remainder-special.hash; do \
	     cmp tests/corpus/$$f $(BUILD_DIR)/ieee-remainder-committed/$$f || exit 1; \
	   done && python3 tools/check-ieee-remainder.py --fresh --seed $$seed --count 1000 --probe $(IEEE_REMAINDER_PROBE) --corpus $(BUILD_DIR)/oracle-ieee-remainder --unit $(APP_DIR)/testIeee_remainder$(EXE_EXTENSION) && python3 tools/check-ieee-remainder-numeric.py --probe $(HASH_PROBE) --corpus $(BUILD_DIR)/oracle-ieee-remainder; \
	 elif [ $$rc -eq 3 ]; then echo 'IEEE remainder oracle: SKIPPED optional pinned generation'; else exit $$rc; fi
	@python3 tools/check-ieee-remainder-oracle.py --work $(BUILD_DIR)/ieee-remainder-oracle-controls --probe $(IEEE_REMAINDER_PROBE)
IEEE_REMAINDER_BENCH := $(APP_DIR)/tools/bench-ieee-remainder$(EXE_EXTENSION)
$(IEEE_REMAINDER_BENCH): tools/bench-ieee-remainder.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-ieee-remainder
bench-ieee-remainder: $(IEEE_REMAINDER_BENCH)
	@$(IEEE_REMAINDER_BENCH)
IEEE_REMAINDER_PORTABLE_PROBE := $(APP_DIR)/tools/probe-ieee-remainder-portable$(EXE_EXTENSION)
$(IEEE_REMAINDER_PORTABLE_PROBE): tools/probe-ieee-remainder.c tests/ieee_remainder_probe.h tests/corpus_hash.h src/elementary/ieee_remainder.c src/elementary/elem_common.h Makefile $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -DGMATH_BUILD -DGMATH_IEEE_REMAINDER_PORTABLE_BITS -o $@ tools/probe-ieee-remainder.c src/elementary/ieee_remainder.c $(TEST_LINK_FLAGS)
.PHONY: check-ieee-remainder-portable check-planted-ieee-remainder-portable
check-ieee-remainder-portable: $(IEEE_REMAINDER_PORTABLE_PROBE) check-planted-ieee-remainder-portable
	@python3 tools/check-ieee-remainder.py --probe $(IEEE_REMAINDER_PORTABLE_PROBE) --corpus $(CORPUS_DIR)
check-planted-ieee-remainder-portable: $(APP_DIR)/$(STATIC_TARGET) $(OBJ_DIR)/tests/test_ieee_remainder.o
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE) -DGMATH_IEEE_REMAINDER_PORTABLE_BITS' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' \
	 PLANT_RAW_LDFLAGS='$(TEST_LINK_FLAGS)' PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_ieee_remainder.o' \
	 PLANT_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' PLANT_WORK='$(BUILD_DIR)/planted-ieee-remainder-portable' PLANT_EXPECT_PORTABLE='1' \
	 python3 tools/check-planted-ieee-remainder.py

# Actual prior IEEE remainder builds are optional, with caller-declared identity.
IEEE_REMAINDER_REFERENCE_OBJECT ?=
IEEE_REMAINDER_REFERENCE_METADATA ?= $(if $(strip $(IEEE_REMAINDER_REFERENCE_OBJECT)),$(IEEE_REMAINDER_REFERENCE_OBJECT).json)
IEEE_REMAINDER_BASELINE_DIR ?= $(BUILD_DIR)/ieee-remainder-baseline
.PHONY: build-ieee-remainder-baseline ieee-remainder-reference-force
ieee-remainder-reference-force:
build-ieee-remainder-baseline: $(FLAGS_STAMP) | $(LIBVER_GEN)
	@python3 tools/build-ieee-remainder-baseline.py --out "$(IEEE_REMAINDER_BASELINE_DIR)" --cc='$(CC)' --flags='$(LIB_CFLAGS) $(INCLUDE)' --nm='$(if $(strip $(NM)),$(NM),nm)' --objcopy='$(if $(strip $(OBJCOPY)),$(OBJCOPY),objcopy)'
IEEE_REMAINDER_PRIOR_PROBE := $(APP_DIR)/tools/probe-ieee-remainder-prior$(EXE_EXTENSION)
IEEE_REMAINDER_PRIOR_BENCH := $(APP_DIR)/tools/bench-ieee-remainder-prior$(EXE_EXTENSION)
$(IEEE_REMAINDER_PRIOR_PROBE): tools/probe-ieee-remainder.c tests/ieee_remainder_initial.h tests/ieee_remainder_probe.h tests/ieee_remainder_prior.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(IEEE_REMAINDER_REFERENCE_OBJECT) $(IEEE_REMAINDER_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) ieee-remainder-reference-force
	@test -n "$(IEEE_REMAINDER_REFERENCE_OBJECT)" || { echo 'IEEE remainder probe requires IEEE_REMAINDER_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(IEEE_REMAINDER_REFERENCE_OBJECT)" "$(IEEE_REMAINDER_REFERENCE_METADATA)" --family ieee_remainder --expected-revision a54cfbacafa735c0bc7fd1a56af869b8877fa501 --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_IEEE_REMAINDER_PRIOR -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(IEEE_REMAINDER_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
$(IEEE_REMAINDER_PRIOR_BENCH): tools/bench-ieee-remainder.c tests/ieee_remainder_probe.h tests/corpus_hash.h tests/ieee_remainder_prior.h $(APP_DIR)/$(STATIC_TARGET) $(IEEE_REMAINDER_REFERENCE_OBJECT) $(IEEE_REMAINDER_REFERENCE_METADATA) tools/adjacent_baseline.py $(FLAGS_STAMP) ieee-remainder-reference-force
	@test -n "$(IEEE_REMAINDER_REFERENCE_OBJECT)" || { echo 'IEEE remainder benchmark requires IEEE_REMAINDER_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/adjacent_baseline.py "$(IEEE_REMAINDER_REFERENCE_OBJECT)" "$(IEEE_REMAINDER_REFERENCE_METADATA)" --family ieee_remainder --expected-revision a54cfbacafa735c0bc7fd1a56af869b8877fa501 --flags='$(LIB_CFLAGS) $(INCLUDE)' --cc='$(CC)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_IEEE_REMAINDER_PRIOR -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(IEEE_REMAINDER_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
.PHONY: check-ieee-remainder-prior bench-ieee-remainder-prior
check-ieee-remainder-prior: $(IEEE_REMAINDER_PRIOR_PROBE)
	@python3 tools/check-ieee-remainder-prior.py $(IEEE_REMAINDER_PRIOR_PROBE) --metadata "$(IEEE_REMAINDER_REFERENCE_METADATA)" --corpus $(CORPUS_DIR)
bench-ieee-remainder-prior: $(IEEE_REMAINDER_PRIOR_BENCH)
	@$(IEEE_REMAINDER_PRIOR_BENCH)

.PHONY: check-ieee-remainder-prior-driver
check-ieee-remainder-prior-driver:
	@python3 tools/check-ieee-remainder-prior.py --calibrate

.PHONY: check-ieee-remainder-prior-controls
check-ieee-remainder-prior-controls: $(APP_DIR)/$(STATIC_TARGET) $(IEEE_REMAINDER_REFERENCE_OBJECT) $(IEEE_REMAINDER_REFERENCE_METADATA)
	@test -n "$(IEEE_REMAINDER_REFERENCE_OBJECT)" || { echo 'IEEE native controls require IEEE_REMAINDER_REFERENCE_OBJECT' >&2; exit 1; }
	@NATIVE_CC='$(CC)' NATIVE_CFLAGS='$(CFLAGS) $(INCLUDE)' NATIVE_LIB_CFLAGS='$(LIB_CFLAGS) $(INCLUDE)' \
	 NATIVE_LDFLAGS='$(TEST_LINK_FLAGS)' NATIVE_LIBRARY='$(APP_DIR)/$(STATIC_TARGET)' NATIVE_REFERENCE='$(IEEE_REMAINDER_REFERENCE_OBJECT)' \
	 NATIVE_NM='$(NM)' NATIVE_OBJCOPY='$(OBJCOPY)' NATIVE_METADATA='$(IEEE_REMAINDER_REFERENCE_METADATA)' NATIVE_CORPUS='$(CORPUS_DIR)' NATIVE_WORK='$(BUILD_DIR)/ieee-remainder-prior-controls' \
	 python3 tools/check-ieee-remainder-prior-controls.py

NEARBY_PROBE := $(APP_DIR)/tools/probe-nearby$(EXE_EXTENSION)
$(NEARBY_PROBE): tools/probe-nearby.c tests/nearby_probe.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-nearby oracle-nearby
check-nearby: $(NEARBY_PROBE)
	@python3 tools/check-nearby.py --probe $(NEARBY_PROBE)
oracle-nearby:
	@$(ORACLE) nearby --out $(CORPUS_DIR) --seed 20261028 --count 2000
.PHONY: check-planted-nearby
check-planted-nearby: $(OBJ_DIR)/tests/test_nearby.o $(APP_DIR)/$(STATIC_TARGET)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_nearby.o' \
	 PLANT_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS)' \
	 PLANT_UNIT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' PLANT_WORK='$(BUILD_DIR)/planted-nearby' \
	 python3 tools/check-planted-nearby.py
.PHONY: check-nearby-controls check-nearby-oracle
check-nearby-controls: $(NEARBY_PROBE) $(APP_DIR)/testNearby$(EXE_EXTENSION) $(HASH_PROBE)
	@python3 tools/check-nearby-controls.py --probe $(NEARBY_PROBE)
check-nearby-oracle: check-nearby $(NEARBY_PROBE) $(APP_DIR)/testNearby$(EXE_EXTENSION) $(HASH_PROBE)
	@seed=$$(od -An -N4 -tu4 /dev/urandom | tr -d ' '); rc=0; \
	 $(ORACLE) fresh-nearby --out $(BUILD_DIR)/oracle-nearby --seed $$seed --count 2000 || rc=$$?; \
	 if [ $$rc -eq 3 ]; then echo 'nearby pinned fresh: SKIPPED optional engine'; \
	 elif [ $$rc -ne 0 ]; then exit $$rc; \
	 else $(ORACLE) nearby --out $(BUILD_DIR)/nearby-committed --seed 20261028 --count 2000 && \
	   for f in nearbyint-special.corpus nearbyintf-special.corpus nearbyint.corpus nearbyintf.corpus nearby-special.hash; do \
	     cmp $(CORPUS_DIR)/$$f $(BUILD_DIR)/nearby-committed/$$f || exit 1; \
	   done && python3 tools/check-nearby-controls.py --probe $(NEARBY_PROBE) --unit $(APP_DIR)/testNearby$(EXE_EXTENSION) \
	     --numeric-probe $(HASH_PROBE) --fresh $(BUILD_DIR)/oracle-nearby --seed $$seed --count 2000; \
	 fi
.PHONY: check-nearby-oracle-controls
check-nearby-oracle-controls:
	@python3 tools/check-nearby-oracle.py --work $(BUILD_DIR)/nearby-oracle-controls
NEARBY_BENCH := $(APP_DIR)/tools/bench-nearby$(EXE_EXTENSION)
$(NEARBY_BENCH): tools/bench-nearby.c $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-nearby
bench-nearby: $(NEARBY_BENCH)
	@$(NEARBY_BENCH)
NEARBY_LINK_PROBE := $(APP_DIR)/tools/probe-nearby-link$(EXE_EXTENSION)
$(NEARBY_LINK_PROBE): tools/probe-nearby-link.c src/elementary/nearby_mode.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(LIB_CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET)
.PHONY: check-nearby-link
check-nearby-link: $(NEARBY_LINK_PROBE)
NEARBY_PLATFORM_PROBE := $(APP_DIR)/tools/probe-nearby-platform$(EXE_EXTENSION)
$(NEARBY_PLATFORM_PROBE): tools/probe-nearby-link.c src/elementary/nearby_mode.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(LIB_CFLAGS) $(INCLUDE) -DGMATH_NEARBY_LINK_ALLOW_FENV -o $@ $< $(APP_DIR)/$(STATIC_TARGET) -lm
check-nearby-link: $(NEARBY_PLATFORM_PROBE)
	@$(NEARBY_LINK_PROBE)
	@$(NEARBY_PLATFORM_PROBE)
.PHONY: check-product
check-product: | $(LIBVER_GEN) prepare-corpora ## Fail unless every way of making an exact product, and the choice of one at load time, gives the committed corpus hash
	@CC='$(CC)' PRODUCT_CFLAGS='$(CFLAGS) $(INCLUDE)' PRODUCT_WORK='$(BUILD_DIR)/product' tools/check-product.sh
.PHONY: check-rounding-mode
check-rounding-mode: | $(LIBVER_GEN) ## Fail unless the rounding mode is read from the processor, and rightly
	@CC='$(CC)' MODE_CFLAGS='$(ARCH_FP_FLAGS) $(INCLUDE)' MODE_WORK='$(BUILD_DIR)/rounding-mode' tools/check-rounding-mode.sh
.PHONY: check-nearby-mode-plants
check-nearby-mode-plants:
	@MODE_CC='$(CC)' MODE_FLAGS='$(LIB_CFLAGS) $(INCLUDE)' MODE_WORK='$(BUILD_DIR)/nearby-mode-plants' python3 tools/check-nearby-mode-plants.py

CURRENTINT_PROBE := $(APP_DIR)/tools/probe-currentint$(EXE_EXTENSION)
$(CURRENTINT_PROBE): tools/probe-currentint.c tests/current_ir_probe.h tests/current_ir_prior.h tests/corpus_hash.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-currentint check-currentint-oracle oracle-currentint
check-currentint: $(CURRENTINT_PROBE)
	@python3 tools/check-currentint.py --probe $(CURRENTINT_PROBE)
oracle-currentint:
	@$(ORACLE) currentint --out $(CORPUS_DIR) --seed 20261028 --count 2000
check-currentint-oracle: check-currentint $(APP_DIR)/testCurrentint$(EXE_EXTENSION) $(HASH_PROBE)
	@seed=$$(od -An -N4 -tu4 /dev/urandom | tr -d ' '); rc=0; \
	 $(ORACLE) fresh-currentint --out $(BUILD_DIR)/oracle-currentint --seed $$seed --count 2000 || rc=$$?; \
	 if [ $$rc -eq 3 ]; then echo 'currentint fresh: SKIPPED optional engine'; \
	 elif [ $$rc -ne 0 ]; then exit $$rc; \
	 else $(ORACLE) currentint --out $(BUILD_DIR)/currentint-committed --seed 20261028 --count 2000 && \
	   for f in currentint64-special.corpus currentint32-special.corpus currentint-special.hash lrint.corpus lrintf.corpus llrint.corpus llrintf.corpus; do \
	     cmp $(CORPUS_DIR)/$$f $(BUILD_DIR)/currentint-committed/$$f || exit 1; \
	   done && python3 tools/check-currentint.py --probe $(CURRENTINT_PROBE) --unit $(APP_DIR)/testCurrentint$(EXE_EXTENSION) \
	     --numeric $(HASH_PROBE) --fresh --directory $(BUILD_DIR)/oracle-currentint --seed $$seed --count 2000; \
	 fi
.PHONY: check-planted-currentint
check-planted-currentint: $(OBJ_DIR)/tests/test_currentint.o $(APP_DIR)/$(STATIC_TARGET)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_currentint.o' \
	 PLANT_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS)' \
	 PLANT_UNIT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' PLANT_WORK='$(BUILD_DIR)/planted-currentint' \
	 python3 tools/check-planted-currentint.py
.PHONY: check-currentint-controls check-currentint-link
check-currentint-controls: $(CURRENTINT_PROBE)
	@python3 tools/check-currentint-controls.py --probe $(CURRENTINT_PROBE)
CURRENTINT_LINK := $(APP_DIR)/tools/probe-currentint-link$(EXE_EXTENSION)
$(CURRENTINT_LINK): tools/probe-currentint-link.c src/elementary/nearby_mode.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(LIB_CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET)
CURRENTINT_PLATFORM_LINK := $(APP_DIR)/tools/probe-currentint-platform$(EXE_EXTENSION)
$(CURRENTINT_PLATFORM_LINK): tools/probe-currentint-link.c src/elementary/nearby_mode.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(LIB_CFLAGS) $(INCLUDE) -DGMATH_CURRENTINT_LINK_ALLOW_FENV -o $@ $< $(APP_DIR)/$(STATIC_TARGET) -lm
check-currentint-link: $(CURRENTINT_LINK) $(CURRENTINT_PLATFORM_LINK)
	@$(CURRENTINT_LINK)
	@$(CURRENTINT_PLATFORM_LINK)
.PHONY: check-currentint-oracle-controls
check-currentint-oracle-controls:
	@python3 tools/check-currentint-oracle.py --work $(BUILD_DIR)/currentint-oracle-controls
CURRENTINT_BENCH := $(APP_DIR)/tools/bench-currentint$(EXE_EXTENSION)
$(CURRENTINT_BENCH): tools/bench-currentint.c tests/current_ir_prior.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-currentint
bench-currentint: $(CURRENTINT_BENCH)
	@$(CURRENTINT_BENCH)
.PHONY: check-currentint-bench-controls
check-currentint-bench-controls: $(APP_DIR)/$(STATIC_TARGET)
	@BENCH_CC='$(CC)' BENCH_CFLAGS='$(CFLAGS) $(INCLUDE)' BENCH_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' \
	 BENCH_LDFLAGS='$(TEST_LINK_FLAGS)' BENCH_WORK='$(BUILD_DIR)/currentint-bench-controls' python3 tools/check-currentint-bench.py

# Explicit actual-prior conversion tools need no Git history in default builds.
CURRENTINT_REFERENCE_OBJECT ?=
CURRENTINT_REFERENCE_METADATA ?= $(if $(strip $(CURRENTINT_REFERENCE_OBJECT)),$(CURRENTINT_REFERENCE_OBJECT).json)
CURRENTINT_REFERENCE_REVISION ?= dfac51e736ab4af0e401064f8b414780140f08ff
.PHONY: currentint-reference-force
currentint-reference-force:
CURRENTINT_REFERENCE_PROBE := $(APP_DIR)/tools/probe-currentint-prior$(EXE_EXTENSION)
$(CURRENTINT_REFERENCE_PROBE): tools/probe-currentint.c tests/current_ir_probe.h tests/current_ir_prior.h $(APP_DIR)/$(STATIC_TARGET) $(CURRENTINT_REFERENCE_OBJECT) $(CURRENTINT_REFERENCE_METADATA) $(FLAGS_STAMP) currentint-reference-force tools/currentint_baseline.py
	@test -n "$(CURRENTINT_REFERENCE_OBJECT)" || { echo 'currentint prior probe requires CURRENTINT_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/currentint_baseline.py "$(CURRENTINT_REFERENCE_OBJECT)" "$(CURRENTINT_REFERENCE_METADATA)" --cc='$(CC)' --flags='$(LIB_CFLAGS) $(INCLUDE)' --expected-revision='$(CURRENTINT_REFERENCE_REVISION)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_CURRENTINT_REFERENCE -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(CURRENTINT_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
CURRENTINT_REFERENCE_BENCH := $(APP_DIR)/tools/bench-currentint-prior$(EXE_EXTENSION)
$(CURRENTINT_REFERENCE_BENCH): tools/bench-currentint.c tests/current_ir_prior.h $(APP_DIR)/$(STATIC_TARGET) $(CURRENTINT_REFERENCE_OBJECT) $(CURRENTINT_REFERENCE_METADATA) $(FLAGS_STAMP) currentint-reference-force tools/currentint_baseline.py
	@test -n "$(CURRENTINT_REFERENCE_OBJECT)" || { echo 'currentint prior benchmark requires CURRENTINT_REFERENCE_OBJECT' >&2; exit 1; }
	@mkdir -p $(dir $@)
	@python3 tools/currentint_baseline.py "$(CURRENTINT_REFERENCE_OBJECT)" "$(CURRENTINT_REFERENCE_METADATA)" --cc='$(CC)' --flags='$(LIB_CFLAGS) $(INCLUDE)' --expected-revision='$(CURRENTINT_REFERENCE_REVISION)' --header "$@.identity.h"
	$(CC) $(CFLAGS) $(INCLUDE) -include "$@.identity.h" -DGMATH_CURRENTINT_REFERENCE -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(CURRENTINT_REFERENCE_OBJECT) $(TEST_LINK_FLAGS)
.PHONY: check-currentint-prior bench-currentint-prior
check-currentint-prior: $(CURRENTINT_REFERENCE_PROBE)
	@$(CURRENTINT_REFERENCE_PROBE) --control-cases
	@$(CURRENTINT_REFERENCE_PROBE) --baseline-identify
	@python3 tools/check-currentint.py --probe $(CURRENTINT_REFERENCE_PROBE)
bench-currentint-prior: $(CURRENTINT_REFERENCE_BENCH)
	@$(CURRENTINT_REFERENCE_BENCH)

.PHONY: check-currentint-baseline-controls
check-currentint-baseline-controls:
	@python3 tools/check-currentint-baseline.py --cc='$(CC)' --flags='$(LIB_CFLAGS) $(INCLUDE)'
	@python3 tools/check-currentint-history.py --cc='$(CC)' --flags='$(LIB_CFLAGS) $(INCLUDE)' --nm='$(if $(strip $(NM)),$(NM),nm)' --objcopy='$(if $(strip $(OBJCOPY)),$(OBJCOPY),objcopy)'

CURRENTINT_BASELINE_DIR ?= $(BUILD_DIR)/currentint-baseline
.PHONY: build-currentint-baseline
build-currentint-baseline: $(FLAGS_STAMP) | $(LIBVER_GEN)
	@python3 tools/build-currentint-baseline.py --out "$(CURRENTINT_BASELINE_DIR)" --cc='$(CC)' --flags='$(LIB_CFLAGS) $(INCLUDE)' --revision='$(CURRENTINT_REFERENCE_REVISION)' --nm='$(if $(strip $(NM)),$(NM),nm)' --objcopy='$(if $(strip $(OBJCOPY)),$(OBJCOPY),objcopy)'

POSITIVE_DIFFERENCE_PROBE := $(APP_DIR)/tools/probe-positive-difference$(EXE_EXTENSION)
$(POSITIVE_DIFFERENCE_PROBE): tools/probe-positive-difference.c tests/positive_difference_probe.h tests/fp_controls.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-positive-difference oracle-positive-difference check-positive-difference-oracle
check-positive-difference: $(POSITIVE_DIFFERENCE_PROBE)
	@python3 tools/check-positive-difference.py --probe $(POSITIVE_DIFFERENCE_PROBE)
oracle-positive-difference:
	@$(ORACLE) positive_difference --out $(CORPUS_DIR) --seed 20261028 --count 2000
check-positive-difference-oracle: check-positive-difference $(APP_DIR)/testPositive_difference$(EXE_EXTENSION) $(HASH_PROBE)
	@seed=$$(od -An -N4 -tu4 /dev/urandom | tr -d ' '); rc=0; \
	 $(ORACLE) fresh-positive_difference --out $(BUILD_DIR)/oracle-positive-difference --seed $$seed --count 2000 || rc=$$?; \
	 if [ $$rc -eq 3 ]; then echo 'positive difference fresh: SKIPPED optional engine'; \
	 elif [ $$rc -ne 0 ]; then exit $$rc; \
	 else $(ORACLE) positive_difference --out $(BUILD_DIR)/positive-difference-committed --seed 20261028 --count 2000 && \
	   for f in fdim64-special.corpus fdim32-special.corpus fdim-special.hash fdim.corpus fdimf.corpus; do \
	     cmp $(CORPUS_DIR)/$$f $(BUILD_DIR)/positive-difference-committed/$$f || exit 1; \
	   done && python3 tools/check-positive-difference.py --probe $(POSITIVE_DIFFERENCE_PROBE) --unit $(APP_DIR)/testPositive_difference$(EXE_EXTENSION) \
	     --numeric $(HASH_PROBE) --fresh --directory $(BUILD_DIR)/oracle-positive-difference --seed $$seed --count 2000; \
	 fi
.PHONY: check-planted-positive-difference
check-planted-positive-difference: $(OBJ_DIR)/tests/test_positive_difference.o $(APP_DIR)/$(STATIC_TARGET)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_positive_difference.o' \
	 PLANT_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS)' \
	 PLANT_UNIT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' PLANT_WORK='$(BUILD_DIR)/planted-positive-difference' \
	 python3 tools/check-planted-positive-difference.py
.PHONY: check-positive-difference-controls
check-positive-difference-controls: $(POSITIVE_DIFFERENCE_PROBE) $(HASH_PROBE)
	@python3 tools/check-positive-difference-controls.py --probe $(POSITIVE_DIFFERENCE_PROBE) --numeric $(HASH_PROBE)
.PHONY: check-positive-difference-harness
check-positive-difference-harness: $(APP_DIR)/$(STATIC_TARGET)
	@HARNESS_CC='$(CC)' HARNESS_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 HARNESS_CXX='$(CXX)' HARNESS_CXXFLAGS='$(CXXFLAGS) $(INCLUDE)' \
	 HARNESS_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' HARNESS_LDFLAGS='$(TEST_LINK_FLAGS)' \
	 HARNESS_WORK='$(BUILD_DIR)/positive-difference-harness' python3 tools/check-positive-difference-harness.py

.PHONY: check-positive-difference-oracle-controls
check-positive-difference-oracle-controls:
	@python3 tools/check-positive-difference-oracle.py --work $(BUILD_DIR)/positive-difference-oracle-controls
POSITIVE_DIFFERENCE_BENCH := $(APP_DIR)/tools/bench-positive-difference$(EXE_EXTENSION)
$(POSITIVE_DIFFERENCE_BENCH): tools/bench-positive-difference.c tests/fp_controls.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: bench-positive-difference
POSITIVE_DIFFERENCE_BENCH_OUT ?= $(BUILD_DIR)/positive-difference-benchmark
POSITIVE_DIFFERENCE_BENCH_RUNS ?= 1
bench-positive-difference: $(POSITIVE_DIFFERENCE_BENCH)
	@python3 tools/run-positive-difference-benchmark.py --binary $(POSITIVE_DIFFERENCE_BENCH) --archive $(APP_DIR)/$(STATIC_TARGET) \
	 --cc='$(CC)' --flags='$(CFLAGS) $(INCLUDE)' --library-flags='$(LIB_CFLAGS) $(INCLUDE)' \
	 --out '$(POSITIVE_DIFFERENCE_BENCH_OUT)' --runs '$(POSITIVE_DIFFERENCE_BENCH_RUNS)'
.PHONY: check-positive-difference-bench-controls
check-positive-difference-bench-controls: $(APP_DIR)/$(STATIC_TARGET)
	@BENCH_CC='$(CC)' BENCH_CFLAGS='$(CFLAGS) $(INCLUDE)' BENCH_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' \
	 BENCH_LDFLAGS='$(TEST_LINK_FLAGS)' BENCH_WORK='$(BUILD_DIR)/positive-difference-bench-controls' \
	 python3 tools/check-positive-difference-bench.py --controls

ATAN_PROBE := $(APP_DIR)/tools/probe-atan$(EXE_EXTENSION)
$(ATAN_PROBE): tools/probe-atan.c tests/atan_probe.h tests/atan_corpus.h tests/fp_controls.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)
.PHONY: check-atan oracle-atan check-atan-oracle
check-atan: $(ATAN_PROBE) tools/oracle/check_atan_budget.py
	@python3 tools/check-atan.py --probe $(ATAN_PROBE)
oracle-atan:
	@$(ORACLE) atan --out $(CORPUS_DIR) --seed 20261028 --count 2000
check-atan-oracle: check-atan $(APP_DIR)/testAtan$(EXE_EXTENSION) $(HASH_PROBE)
	@seed=$$(od -An -N4 -tu4 /dev/urandom | tr -d ' '); rc=0; \
	 $(ORACLE) fresh-atan --out $(BUILD_DIR)/oracle-atan --seed $$seed --count 2000 || rc=$$?; \
	 if [ $$rc -eq 3 ]; then echo 'atan fresh: SKIPPED optional engine'; \
	 elif [ $$rc -ne 0 ]; then exit $$rc; \
	 else $(ORACLE) budget-atan && $(ORACLE) atan --out $(BUILD_DIR)/atan-committed --seed 20261028 --count 2000 && \
	   for f in atan-special.corpus atan.corpus; do \
	     cmp $(CORPUS_DIR)/$$f $(BUILD_DIR)/atan-committed/$$f || exit 1; \
	   done && python3 tools/check-atan.py --probe $(ATAN_PROBE) --unit $(APP_DIR)/testAtan$(EXE_EXTENSION) \
	     --numeric $(HASH_PROBE) --fresh --directory $(BUILD_DIR)/oracle-atan --seed $$seed --count 2000; \
	 fi

.PHONY: check-planted-atan
check-planted-atan: $(OBJ_DIR)/tests/test_atan.o $(APP_DIR)/$(STATIC_TARGET)
	@PLANT_CC='$(CC)' PLANT_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLANT_CXX='$(CXX) $(CXXFLAGS)' PLANT_TEST_OBJ='$(OBJ_DIR)/tests/test_atan.o' \
	 PLANT_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' PLANT_LDFLAGS='$(TEST_LINK_FLAGS)' \
	 PLANT_UNIT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' PLANT_WORK='$(BUILD_DIR)/planted-atan' \
	 python3 tools/check-planted-atan.py

.PHONY: check-atan-harness
check-atan-harness: $(APP_DIR)/$(STATIC_TARGET)
	@HARNESS_CC='$(CC)' HARNESS_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 HARNESS_CXX='$(CXX)' HARNESS_CXXFLAGS='$(CXXFLAGS) $(INCLUDE)' \
	 HARNESS_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' HARNESS_LDFLAGS='$(TEST_LINK_FLAGS)' \
	 HARNESS_WORK='$(BUILD_DIR)/atan-harness' python3 tools/check-atan-harness.py

.PHONY: check-atan-controls
check-atan-controls: $(ATAN_PROBE) $(APP_DIR)/testAtan$(EXE_EXTENSION) $(HASH_PROBE)
	@CONTROL_CC='$(CC)' CONTROL_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 CONTROL_CXX='$(CXX)' CONTROL_CXXFLAGS='$(CXXFLAGS) $(INCLUDE)' \
	 CONTROL_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' CONTROL_LDFLAGS='$(TEST_LINK_FLAGS)' \
	 CONTROL_UNIT_LDFLAGS='$(TEST_LINK_FLAGS) $(GTEST_FLAGS)' CONTROL_WORK='$(BUILD_DIR)/atan-controls' \
	 python3 tools/check-atan-controls.py --probe $(ATAN_PROBE) --unit $(APP_DIR)/testAtan$(EXE_EXTENSION) --numeric $(HASH_PROBE)

.PHONY: check-atan-oracle-controls
check-atan-oracle-controls:
	@python3 tools/check-atan-oracle.py --work $(BUILD_DIR)/atan-oracle-controls

ATAN_BENCH := $(APP_DIR)/tools/bench-atan$(EXE_EXTENSION)
$(ATAN_BENCH): tools/bench-atan.c tests/atan_corpus.h tests/atan_probe.h tests/fp_controls.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -o $@ $< $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS)

ATAN_BENCH_OUT ?= $(BUILD_DIR)/atan-benchmark
ATAN_BENCH_RUNS ?= 1
.PHONY: bench-atan check-atan-bench-controls
bench-atan: $(ATAN_BENCH)
	@python3 tools/run-atan-benchmark.py --binary $(ATAN_BENCH) --archive $(APP_DIR)/$(STATIC_TARGET) \
	 --cc '$(CC)' --flags '$(CFLAGS) $(INCLUDE)' --library-flags '$(LIB_CFLAGS) $(INCLUDE)' \
	 --out '$(ATAN_BENCH_OUT)' --runs '$(ATAN_BENCH_RUNS)'
check-atan-bench-controls: $(APP_DIR)/$(STATIC_TARGET)
	@BENCH_CC='$(CC)' BENCH_CFLAGS='$(CFLAGS) $(INCLUDE)' BENCH_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' \
	 BENCH_LDFLAGS='$(TEST_LINK_FLAGS)' BENCH_WORK='$(BUILD_DIR)/atan-bench-controls' \
	 python3 tools/check-atan-bench.py --controls

.PHONY: check-production-link
check-production-link: $(APP_DIR)/$(TARGET) $(APP_DIR)/$(STATIC_TARGET)
	@LINK_CC='$(CC)' LINK_CXX='$(CXX)' LINK_CFLAGS='$(CFLAGS) $(INCLUDE)' \
	 python3 tools/check-production-link.py --shared $(APP_DIR)/$(TARGET) --archive $(APP_DIR)/$(STATIC_TARGET) \
	 --examples $(APP_DIR)/examples --prefix '$(PREFIX)' --build-dir '$(BUILD_DIR)' \
	 --work $(BUILD_DIR)/production-link

.PHONY: check-x87-rounding
X87_CC ?= $(CC)
X87_RUNNER ?=
check-x87-rounding: $(LIBVER_GEN) tools/check-x87-rounding.py tools/probe-x87-rounding.c src/elementary/nearby_mode.h
	@X87_CC='$(X87_CC)' X87_DEFAULT_CC='$(CC)' X87_RUNNER='$(X87_RUNNER)' X87_FLAGS='$(LIB_CFLAGS) $(INCLUDE)' \
	 X87_WORK='$(BUILD_DIR)/x87-rounding' python3 tools/check-x87-rounding.py

.PHONY: prepare-atan-corpus check-atan-cache clean-atan-corpus
prepare-atan-corpus:
	@python3 tools/prepare-atan-corpus.py --directory '$(CORPUS_DIR)'
check-atan-cache: prepare-atan-corpus
	@python3 tools/check-atan-cache.py --directory '$(CORPUS_DIR)' --prefix '$(PREFIX)'

# Order every default gate, direct hash client and unit execution after cache
# preparation. Existing corrupt files fail; only absent files are materialized.
$(TEST_GATES) test test-asan test-valgrind test-valgrind-quiet $(HASH_PROBE) $(APP_DIR)/testAtan$(EXE_EXTENSION) $(ASAN_APP_DIR)/testAtan$(EXE_EXTENSION) bench-atan check-atan check-planted-atan check-atan-controls check-atan-harness check-atan-oracle-controls check-atan-bench-controls: | prepare-atan-corpus

clean: clean-atan-corpus
clean-atan-corpus:
	@rm -f -- '$(CORPUS_DIR)/atan.corpus' '$(CORPUS_DIR)/atan-special.corpus'

.PHONY: prepare-grid-corpora check-grid-cache clean-grid-corpora
prepare-grid-corpora:
	@python3 tools/prepare-grid-corpora.py --directory '$(CORPUS_DIR)'
check-grid-cache: prepare-grid-corpora
	@python3 tools/check-grid-cache.py --directory '$(CORPUS_DIR)' --prefix '$(PREFIX)'
GRID_DIRECT_TARGETS := test test-asan test-valgrind test-valgrind-quiet corpus-hash-update $(HASH_PROBE) $(TEST_EXECUTABLES) $(ASAN_TEST_EXECUTABLES) check-nearby check-planted-nearby check-nearby-controls check-nearby-oracle check-nearby-oracle-controls check-nearby-mode-plants check-nearby-link
ifneq ($(wildcard tools/current_ir_reference.py),)
GRID_DIRECT_TARGETS += check-currentint check-planted-currentint check-currentint-controls check-currentint-oracle check-currentint-oracle-controls check-currentint-link
endif
ifneq ($(wildcard tools/currentint_baseline.py),)
GRID_DIRECT_TARGETS += check-currentint-prior bench-currentint-prior
endif
ifneq ($(wildcard tools/positive_difference_reference.py),)
GRID_DIRECT_TARGETS += check-positive-difference check-planted-positive-difference check-positive-difference-harness check-positive-difference-controls check-positive-difference-oracle check-positive-difference-oracle-controls check-positive-difference-bench-controls bench-positive-difference
endif
$(TEST_GATES) $(GRID_DIRECT_TARGETS): | prepare-grid-corpora
clean: clean-grid-corpora
clean-grid-corpora:
	@python3 tools/prepare-grid-corpora.py --directory '$(CORPUS_DIR)' --clean

# Stable entry point for standalone/native/cross corpus consumers. Future
# generated corpus families belong here; callers need not track their names.
.PHONY: prepare-corpora
prepare-corpora: prepare-long-double-dd-corpus prepare-atan-corpus prepare-grid-corpora prepare-long-double-nine-corpus prepare-long-double-eleven-corpus prepare-long-double-seventeen-corpus

.PHONY: check-inverse-trig
check-inverse-trig: $(APP_DIR)/testInverse_trig$(EXE_EXTENSION)
	@python3 tools/gen-inverse-trig-coefficients.py --check
	@INVERSE_CC='$(CC)' INVERSE_CXX='$(CXX)' INVERSE_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 INVERSE_LINK='$(CXXFLAGS) $(TEST_LINK_FLAGS) $(TEST_LDFLAGS) $(DEP_LIBS) $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --libs --cflags gtest)' \
	 INVERSE_TEST_OBJ='$(OBJ_DIR)/tests/test_inverse_trig.o' INVERSE_HELPER_OBJ='$(TEST_HELPER_OBJ)' \
	 INVERSE_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' LD_LIBRARY_PATH='$(TEST_LD_PATH)' \
	 python3 tools/check-inverse-trig.py --test '$(APP_DIR)/testInverse_trig$(EXE_EXTENSION)' \
	 --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/planted-inverse-trig'

# Opt-in independent regeneration, outside the ordinary container-free gate.
INVERSE_ORACLE_DIR ?= $(BUILD_DIR)/oracle-inverse-trig
.PHONY: check-inverse-trig-oracle
check-inverse-trig-oracle:
	@$(ORACLE) inverse_trig --out '$(INVERSE_ORACLE_DIR)' --seed 20261101 --count 512
	@cmp '$(CORPUS_DIR)/inverse-trig.corpus' '$(INVERSE_ORACLE_DIR)/inverse-trig.corpus'
	@cmp '$(CORPUS_DIR)/inverse-trig.sha256' '$(INVERSE_ORACLE_DIR)/inverse-trig.sha256'

.PHONY: check-log1p-expm1 check-log1p-expm1-oracle
check-log1p-expm1: $(APP_DIR)/testLog1p_expm1$(EXE_EXTENSION)
	@python3 tools/gen-log1p-expm1-coefficients.py --check
	@python3 tools/oracle/check_tiny_breakpoints.py
	@PLUS_CC='$(CC)' PLUS_CXX='$(CXX)' PLUS_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 PLUS_LINK='$(CXXFLAGS) $(TEST_LINK_FLAGS) $(TEST_LDFLAGS) $(DEP_LIBS) $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --libs --cflags gtest)' \
	 PLUS_TEST_OBJ='$(OBJ_DIR)/tests/test_log1p_expm1.o' PLUS_HELPER_OBJ='$(TEST_HELPER_OBJ)' \
	 PLUS_RUNTIME_OBJ='$(OBJ_DIR)/elementary/log1p_expm1.o $(OBJ_DIR)/elementary/exp_log.o' PLUS_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' LD_LIBRARY_PATH='$(TEST_LD_PATH)' \
	 python3 tools/check-log1p-expm1.py --test '$(APP_DIR)/testLog1p_expm1$(EXE_EXTENSION)' \
	 --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/planted-log1p-expm1'
PLUS_ORACLE_DIR ?= $(BUILD_DIR)/oracle-log1p-expm1
check-log1p-expm1-oracle:
	@$(ORACLE) log1p_expm1 --out '$(PLUS_ORACLE_DIR)' --seed 20261103 --count 512
	@cmp '$(CORPUS_DIR)/log1p-expm1.corpus' '$(PLUS_ORACLE_DIR)/log1p-expm1.corpus'
	@cmp '$(CORPUS_DIR)/log1p-expm1.sha256' '$(PLUS_ORACLE_DIR)/log1p-expm1.sha256'

.PHONY: check-hyperbolic check-hyperbolic-oracle
check-hyperbolic: $(APP_DIR)/testHyperbolic$(EXE_EXTENSION) $(APP_DIR)/$(STATIC_TARGET)
	@python3 tools/gen-hyperbolic-coefficients.py --check
	@HYP_CC='$(CC)' HYP_CXX='$(CXX)' HYP_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 HYP_LINK='$(CXXFLAGS) $(TEST_LINK_FLAGS) $(TEST_LDFLAGS) $(DEP_LIBS) $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --libs --cflags gtest)' \
	 HYP_TEST_OBJ='$(OBJ_DIR)/tests/test_hyperbolic.o' HYP_HELPER_OBJ='$(TEST_HELPER_OBJ)' \
	 HYP_RUNTIME_OBJ='$(OBJ_DIR)/elementary/hyperbolic.o $(OBJ_DIR)/elementary/exp_log.o' HYP_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' LD_LIBRARY_PATH='$(TEST_LD_PATH)' \
	 python3 tools/check-hyperbolic.py --test '$(APP_DIR)/testHyperbolic$(EXE_EXTENSION)' \
	 --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/planted-hyperbolic'
HYP_ORACLE_DIR ?= $(BUILD_DIR)/oracle-hyperbolic
check-hyperbolic-oracle:
	@$(ORACLE) hyperbolic --out '$(HYP_ORACLE_DIR)' --seed 20261105 --count 512
	@cmp '$(CORPUS_DIR)/hyperbolic.corpus' '$(HYP_ORACLE_DIR)/hyperbolic.corpus'
	@cmp '$(CORPUS_DIR)/hyperbolic.sha256' '$(HYP_ORACLE_DIR)/hyperbolic.sha256'

.PHONY: check-inverse-hyperbolic check-inverse-hyperbolic-oracle
check-inverse-hyperbolic: $(APP_DIR)/testInverse_hyperbolic$(EXE_EXTENSION) $(APP_DIR)/$(STATIC_TARGET)
	@python3 tools/gen-inverse-hyperbolic-coefficients.py --check
	@INVH_CC='$(CC)' INVH_CXX='$(CXX)' INVH_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 INVH_LINK='$(CXXFLAGS) $(TEST_LINK_FLAGS) $(TEST_LDFLAGS) $(DEP_LIBS) $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_LOOKUP_PATH) pkg-config --libs --cflags gtest)' \
	 INVH_TEST_OBJ='$(OBJ_DIR)/tests/test_inverse_hyperbolic.o' INVH_HELPER_OBJ='$(TEST_HELPER_OBJ)' \
	 INVH_RUNTIME_OBJ='$(OBJ_DIR)/elementary/inverse_hyperbolic.o $(OBJ_DIR)/elementary/exp_log.o' INVH_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' LD_LIBRARY_PATH='$(TEST_LD_PATH)' \
	 python3 tools/check-inverse-hyperbolic.py --test '$(APP_DIR)/testInverse_hyperbolic$(EXE_EXTENSION)' \
	 --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/planted-inverse-hyperbolic'
INVH_ORACLE_DIR ?= $(BUILD_DIR)/oracle-inverse-hyperbolic
check-inverse-hyperbolic-oracle:
	@$(ORACLE) inverse_hyperbolic --out '$(INVH_ORACLE_DIR)' --seed 20261107 --count 512
	@cmp '$(CORPUS_DIR)/inverse-hyperbolic.corpus' '$(INVH_ORACLE_DIR)/inverse-hyperbolic.corpus'
	@cmp '$(CORPUS_DIR)/inverse-hyperbolic.sha256' '$(INVH_ORACLE_DIR)/inverse-hyperbolic.sha256'
	@$(ORACLE) inverse_hyperbolic --out '$(INVH_ORACLE_DIR)/midpoint-search' --seed 20261108 --count 4096 --midpoint-search
	@python3 tools/select-inverse-hyperbolic-midpoints.py --directory '$(INVH_ORACLE_DIR)/midpoint-search' --check

# The final fifteen Float/Double entry points have an isolated exact/MP core.
REMAINING_PROBE := $(APP_DIR)/tools/probe-remaining$(EXE_EXTENSION)
$(REMAINING_PROBE): tools/probe-remaining.c tests/remaining_probe.h $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) $< $(APP_DIR)/$(STATIC_TARGET) $(DEP_LIBS) $(TEST_LINK_FLAGS) -o $@
REMAINING_MP_PROBE := $(APP_DIR)/tools/probe-remaining-mp$(EXE_EXTENSION)
$(REMAINING_MP_PROBE): tools/probe-remaining-mp.c src/elementary/remaining_mp.h $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) $< -o $@
.PHONY: check-remaining check-remaining-numerical check-remaining-oracle
check-remaining-numerical: $(REMAINING_PROBE) $(REMAINING_MP_PROBE) $(APP_DIR)/testRemaining$(EXE_EXTENSION)
	@$(REMAINING_DECODE_PROBE)
	@python3 tools/check-remaining-optimization.py
	@python3 tools/gen-remaining-coefficients.py --check
	@REMAINING_OBJECTS='$(OBJ_DIR)/elementary/remaining_exact.o $(OBJ_DIR)/elementary/error_gamma.o $(OBJ_DIR)/elementary/float_pow.o' \
	 LD_LIBRARY_PATH='$(TEST_LD_PATH)' python3 tools/check-remaining.py --probe '$(REMAINING_PROBE)' \
	 --mp-probe '$(REMAINING_MP_PROBE)' --test '$(APP_DIR)/testRemaining$(EXE_EXTENSION)' \
	 --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/remaining-check'
check-remaining: check-remaining-numerical
	@REMAINING_CC='$(CC)' REMAINING_CFLAGS='$(PLANT_LIB_CFLAGS) $(INCLUDE)' \
	 REMAINING_LINK='$(DEP_LIBS) $(TEST_LINK_FLAGS)' REMAINING_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' \
	 python3 tools/check-remaining-plants.py --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/remaining-plants'
REMAINING_ORACLE_DIR ?= $(BUILD_DIR)/oracle-remaining
check-remaining-oracle:
	@python3 tools/run-remaining-oracle.py --out '$(REMAINING_ORACLE_DIR)' --seed 20261109 --count 128
	@cmp '$(CORPUS_DIR)/remaining-fifteen.corpus' '$(REMAINING_ORACLE_DIR)/remaining-fifteen.corpus'
	@cmp '$(CORPUS_DIR)/remaining-fifteen.sha256' '$(REMAINING_ORACLE_DIR)/remaining-fifteen.sha256'
.PHONY: check-remaining-fresh
REMAINING_FRESH_DIR ?= $(BUILD_DIR)/fresh-remaining
REMAINING_FRESH_SEED ?= 20261110
REMAINING_FRESH_COUNT ?= 1024
check-remaining-fresh: $(REMAINING_PROBE) $(APP_DIR)/testRemaining$(EXE_EXTENSION)
	@python3 tools/check-remaining.py --probe '$(REMAINING_PROBE)' --test '$(APP_DIR)/testRemaining$(EXE_EXTENSION)' --directory '$(REMAINING_FRESH_DIR)' --work '$(BUILD_DIR)/remaining-fresh-check' --fresh --seed '$(REMAINING_FRESH_SEED)' --count '$(REMAINING_FRESH_COUNT)'
$(REMAINING_PROBE): tests/corpus_hash.h tests/fp_controls.h
$(REMAINING_MP_PROBE): | $(LIBVER_GEN)
REMAINING_DECODE_PROBE := $(APP_DIR)/tools/probe-remaining-decode$(EXE_EXTENSION)
$(REMAINING_DECODE_PROBE): tools/probe-remaining-decode.c src/elementary/remaining_exact.c src/elementary/remaining_mp.h $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) $< $(TEST_LINK_FLAGS) -o $@
check-remaining-numerical: $(REMAINING_DECODE_PROBE)

# Native long-double adapters have an explicitly partitioned ABI gate. The
# unchanged legacy script still judges every pre-existing archive member.
LONG_DOUBLE_PROBE := $(APP_DIR)/tools/probe-long-double$(EXE_EXTENSION)
$(LONG_DOUBLE_PROBE): tools/probe-long-double.c src/elementary/long_double_basic.c src/elementary/long_double_bits.h src/elementary/nearby_mode.h src/elementary/elem_common.h tests/fp_controls.h $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) $< -MMD -MP -MF $@.d $(TEST_LINK_FLAGS) -o $@
-include $(LONG_DOUBLE_PROBE).d
.PHONY: check-long-double check-long-double-controls
check-long-double: $(LONG_DOUBLE_PROBE) $(APP_DIR)/testLong_double$(EXE_EXTENSION)
	@python3 tools/check-long-double.py --probe '$(LONG_DOUBLE_PROBE)' --corpus tests/corpus/long-double-foundation.json
	@LD_LIBRARY_PATH='$(TEST_LD_PATH)' $(APP_DIR)/testLong_double$(EXE_EXTENSION)
check-long-double-controls: $(LONG_DOUBLE_PROBE) $(APP_DIR)/$(STATIC_TARGET)
	@LONG_DOUBLE_CC='$(CC)' LONG_DOUBLE_FLAGS='$(CFLAGS) $(INCLUDE)' \
	 python3 tools/check-long-double-controls.py --probe '$(LONG_DOUBLE_PROBE)' --work '$(BUILD_DIR)/long-double-controls' --archive '$(APP_DIR)/$(STATIC_TARGET)'

$(HASH_PROBE): tests/long_double_native.h tests/corpus/long-double-foundation.corpus tests/corpus/long-double-foundation.hash

# Scaling and adjacency are a separate corpus; foundation populations stay frozen.
LONG_DOUBLE_SCALE_PROBE := $(APP_DIR)/tools/probe-long-double-scale$(EXE_EXTENSION)
LONG_DOUBLE_SCALE_CALLER := $(OBJ_DIR)/tools/probe-long-double-scale.o
# A real external caller and the actual production object; LTO cannot merge TUs.
$(OBJ_DIR)/elementary/long_double_scale.o: LIB_CFLAGS += -fno-lto
$(LONG_DOUBLE_SCALE_CALLER): tools/probe-long-double-scale.c src/elementary/long_double_scale.c src/elementary/long_double_scale_bits.h src/elementary/long_double_bits.h src/elementary/elem_common.h tests/fp_controls.h $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -fno-lto -c $< -MMD -MP -MF $@.d -o $@
$(LONG_DOUBLE_SCALE_PROBE): $(LONG_DOUBLE_SCALE_CALLER) $(OBJ_DIR)/elementary/long_double_scale.o $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fno-lto $(LONG_DOUBLE_SCALE_CALLER) $(OBJ_DIR)/elementary/long_double_scale.o $(TEST_LINK_FLAGS) -o $@
-include $(LONG_DOUBLE_SCALE_CALLER).d
.PHONY: check-long-double-scale check-long-double-scale-controls
check-long-double-scale: $(LONG_DOUBLE_SCALE_PROBE) $(APP_DIR)/testLong_double_scale$(EXE_EXTENSION)
	@python3 tools/check-long-double-scale-abi.py --caller-object '$(LONG_DOUBLE_SCALE_CALLER)'
	@python3 tools/check-long-double-scale.py --probe '$(LONG_DOUBLE_SCALE_PROBE)' --corpus tests/corpus/long-double-scale.json
	@LD_LIBRARY_PATH='$(TEST_LD_PATH)' $(APP_DIR)/testLong_double_scale$(EXE_EXTENSION)
check-long-double-scale-controls: $(LONG_DOUBLE_SCALE_PROBE) $(APP_DIR)/$(STATIC_TARGET)
	@LONG_DOUBLE_SCALE_CC='$(CC)' LONG_DOUBLE_SCALE_FLAGS='$(CFLAGS) $(INCLUDE)' \
	 python3 tools/check-long-double-scale-controls.py --probe '$(LONG_DOUBLE_SCALE_PROBE)' --work '$(BUILD_DIR)/long-double-scale-controls' --archive '$(APP_DIR)/$(STATIC_TARGET)'
$(HASH_PROBE): tests/long_double_scale_native.h tests/corpus/long-double-scale.corpus tests/corpus/long-double-scale.hash

# Nine integer-arithmetic APIs: independent literal references plus actual ABI.
export GMATH_LONG_DOUBLE_NINE_CORPUS_DIR ?= $(CORPUS_DIR)
LONG_DOUBLE_NINE_PROBE := $(APP_DIR)/tools/probe-long-double-nine$(EXE_EXTENSION)
LONG_DOUBLE_NINE_CALLER := $(OBJ_DIR)/tools/probe-long-double-nine.o
$(OBJ_DIR)/elementary/long_double_nine.o: LIB_CFLAGS += -fno-lto
$(LONG_DOUBLE_NINE_CALLER): tools/probe-long-double-nine.c src/elementary/long_double_nine.c src/elementary/long_double_nine_bits.h src/elementary/long_double_bits.h src/elementary/long_double_scale_bits.h tests/fp_controls.h tests/long_double_nine_abi.h $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -fno-lto -c $< -MMD -MP -MF $@.d -o $@
$(LONG_DOUBLE_NINE_PROBE): $(LONG_DOUBLE_NINE_CALLER) $(OBJ_DIR)/elementary/long_double_nine.o $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fno-lto $(LONG_DOUBLE_NINE_CALLER) $(OBJ_DIR)/elementary/long_double_nine.o $(TEST_LINK_FLAGS) -o $@
-include $(LONG_DOUBLE_NINE_CALLER).d
.PHONY: check-long-double-nine check-long-double-nine-controls
check-long-double-nine: $(LONG_DOUBLE_NINE_PROBE) $(APP_DIR)/testLong_double_nine$(EXE_EXTENSION)
	@python3 tools/check-long-double-nine-abi.py --object '$(OBJ_DIR)/elementary/long_double_nine.o'
	@python3 tools/check-long-double-nine-abi.py --caller-object '$(LONG_DOUBLE_NINE_CALLER)'
	@python3 tools/check-long-double-nine.py --probe '$(LONG_DOUBLE_NINE_PROBE)' --directory '$(CORPUS_DIR)'
	@GMATH_LONG_DOUBLE_NINE_CORPUS_DIR='$(CORPUS_DIR)' LD_LIBRARY_PATH='$(TEST_LD_PATH)' $(APP_DIR)/testLong_double_nine$(EXE_EXTENSION)
check-long-double-nine-controls: $(LONG_DOUBLE_NINE_PROBE) $(APP_DIR)/$(STATIC_TARGET)
	@LONG_DOUBLE_NINE_CC='$(CC)' LONG_DOUBLE_NINE_CXX='$(CXX)' LONG_DOUBLE_NINE_FLAGS='$(LIB_CFLAGS) $(INCLUDE)' \
	 LONG_DOUBLE_NINE_LINK='$(TEST_LINK_FLAGS)' LONG_DOUBLE_NINE_CALLER='$(LONG_DOUBLE_NINE_CALLER)' \
	 python3 tools/check-long-double-nine-controls.py --probe '$(LONG_DOUBLE_NINE_PROBE)' --work '$(BUILD_DIR)/long-double-nine-controls' --archive '$(APP_DIR)/$(STATIC_TARGET)' --directory '$(CORPUS_DIR)'
$(HASH_PROBE): tests/long_double_nine_native.h tests/corpus/long-double-nine.seeds tests/corpus/long-double-nine.hash tests/corpus/long-double-nine.json

.PHONY: prepare-long-double-nine-corpus
prepare-long-double-nine-corpus:
	@python3 tools/prepare-long-double-nine.py --directory '$(CORPUS_DIR)'

$(TEST_GATES) test test-asan test-valgrind test-valgrind-quiet $(HASH_PROBE) $(APP_DIR)/testLong_double_nine$(EXE_EXTENSION) $(ASAN_APP_DIR)/testLong_double_nine$(EXE_EXTENSION): | prepare-long-double-nine-corpus
.PHONY: clean-long-double-nine-corpus
clean: clean-long-double-nine-corpus
clean-long-double-nine-corpus:
	@rm -f -- '$(CORPUS_DIR)/long-double-nine.corpus'

# Eleven roots, exponentials, logarithms and power: separate mandatory evidence.
LONG_DOUBLE_ELEVEN_PROBE := $(APP_DIR)/tools/probe-long-double-eleven$(EXE_EXTENSION)
LONG_DOUBLE_ELEVEN_CALLER := $(OBJ_DIR)/tools/probe-long-double-eleven.o
$(OBJ_DIR)/elementary/long_double_eleven.o: LIB_CFLAGS += -fno-lto
$(LONG_DOUBLE_ELEVEN_CALLER): tools/probe-long-double-eleven.c src/elementary/long_double_eleven.c src/elementary/long_double_eleven_bits.h src/elementary/long_double_eleven_interval.h src/elementary/long_double_eleven_exact.h tests/long_double_eleven_abi.h tests/fp_controls.h $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -fno-lto -c $< -MMD -MP -MF $@.d -o $@
$(LONG_DOUBLE_ELEVEN_PROBE): $(LONG_DOUBLE_ELEVEN_CALLER) $(OBJ_DIR)/elementary/long_double_eleven.o $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fno-lto $(LONG_DOUBLE_ELEVEN_CALLER) $(OBJ_DIR)/elementary/long_double_eleven.o $(TEST_LINK_FLAGS) -o $@
-include $(LONG_DOUBLE_ELEVEN_CALLER).d
.PHONY: check-long-double-eleven check-long-double-eleven-controls prepare-long-double-eleven-corpus clean-long-double-eleven-corpus
check-long-double-eleven: $(LONG_DOUBLE_ELEVEN_PROBE) $(APP_DIR)/testLong_double_eleven$(EXE_EXTENSION)
	@python3 tools/check-long-double-eleven-abi.py --self-test
	@python3 tools/check-long-double-eleven-abi.py --object '$(OBJ_DIR)/elementary/long_double_eleven.o'
	@python3 tools/check-long-double-eleven-abi.py --caller-object '$(LONG_DOUBLE_ELEVEN_CALLER)'
	@python3 tools/check-long-double-eleven.py --probe '$(LONG_DOUBLE_ELEVEN_PROBE)' --directory '$(CORPUS_DIR)'
	@LD_LIBRARY_PATH='$(TEST_LD_PATH)' $(APP_DIR)/testLong_double_eleven$(EXE_EXTENSION)
check-long-double-eleven-controls: $(LONG_DOUBLE_ELEVEN_PROBE) $(APP_DIR)/$(STATIC_TARGET)
	@LONG_DOUBLE_ELEVEN_CC='$(CC)' LONG_DOUBLE_ELEVEN_FLAGS='$(LIB_CFLAGS) $(INCLUDE)' \
	 python3 tools/check-long-double-eleven-controls.py --probe '$(LONG_DOUBLE_ELEVEN_PROBE)' --work '$(BUILD_DIR)/long-double-eleven-controls' --directory '$(CORPUS_DIR)'
prepare-long-double-eleven-corpus:
	@python3 tools/prepare-long-double-eleven.py --directory '$(CORPUS_DIR)'
$(TEST_GATES) test test-asan test-valgrind test-valgrind-quiet $(APP_DIR)/testLong_double_eleven$(EXE_EXTENSION) $(ASAN_APP_DIR)/testLong_double_eleven$(EXE_EXTENSION): | prepare-long-double-eleven-corpus
clean: clean-long-double-eleven-corpus
clean-long-double-eleven-corpus:
	@rm -f -- '$(CORPUS_DIR)/long-double-eleven.corpus'

# Required host preflight/fresh validation before the frozen default suite.
# Kept separate because target compiler containers do not expose an engine.
.PHONY: check-long-double-eleven-oracle
check-long-double-eleven-oracle: $(LONG_DOUBLE_ELEVEN_PROBE)
	@python3 tools/check-long-double-eleven-oracle.py --directory '$(CORPUS_DIR)' --probe '$(LONG_DOUBLE_ELEVEN_PROBE)'

# Host entry point: required external oracle must succeed before any suite work.
.PHONY: validate-long-double-eleven-host
validate-long-double-eleven-host:
	+$(MAKE) check-long-double-eleven-oracle && $(MAKE) test

# Final native real functions: immutable compact references, no expanded cache.
LONG_DOUBLE_SEVENTEEN_RAW := $(APP_DIR)/tools/probe-long-double-seventeen$(EXE_EXTENSION)
LONG_DOUBLE_SEVENTEEN_PROBE := $(APP_DIR)/tools/probe-long-double-seventeen-state$(EXE_EXTENSION)
LONG_DOUBLE_SEVENTEEN_CALLER := $(OBJ_DIR)/tools/probe-long-double-seventeen-state.o
$(OBJ_DIR)/elementary/long_double_seventeen.o: LIB_CFLAGS += -fno-lto
$(LONG_DOUBLE_SEVENTEEN_CALLER): tools/probe-long-double-seventeen-state.c tools/long_double_seventeen_probe_input.h src/elementary/long_double_seventeen.c $(wildcard src/elementary/long_double_*.h) tests/long_double_seventeen_abi.h tests/fp_controls.h $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -fno-lto -c $< -MMD -MP -MF $@.d -o $@
$(LONG_DOUBLE_SEVENTEEN_PROBE): $(LONG_DOUBLE_SEVENTEEN_CALLER) $(OBJ_DIR)/elementary/long_double_seventeen.o $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fno-lto $(LONG_DOUBLE_SEVENTEEN_CALLER) $(OBJ_DIR)/elementary/long_double_seventeen.o $(TEST_LINK_FLAGS) -o $@
$(LONG_DOUBLE_SEVENTEEN_RAW): tools/probe-long-double-seventeen.c tools/long_double_seventeen_probe_input.h src/elementary/long_double_seventeen.c $(wildcard src/elementary/long_double_*.h) $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -fno-lto $< $(TEST_LINK_FLAGS) -o $@
-include $(LONG_DOUBLE_SEVENTEEN_CALLER).d
.PHONY: prepare-long-double-seventeen-corpus check-long-double-seventeen check-long-double-seventeen-controls check-long-double-seventeen-state-focused check-long-double-seventeen-oracle validate-long-double-seventeen-host
prepare-long-double-seventeen-corpus:
	@python3 tools/prepare-long-double-seventeen-corpus.py --directory '$(CORPUS_DIR)'
$(TEST_GATES) test test-asan test-valgrind test-valgrind-quiet $(APP_DIR)/testLong_double_seventeen$(EXE_EXTENSION) $(ASAN_APP_DIR)/testLong_double_seventeen$(EXE_EXTENSION): | prepare-long-double-seventeen-corpus
check-long-double-seventeen: $(LONG_DOUBLE_SEVENTEEN_PROBE) $(LONG_DOUBLE_SEVENTEEN_RAW) $(APP_DIR)/testLong_double_seventeen$(EXE_EXTENSION)
	@python3 tools/check-long-double-seventeen-abi.py --self-test
	@python3 tools/check-long-double-seventeen-abi.py --object '$(OBJ_DIR)/elementary/long_double_seventeen.o'
	@python3 tools/check-long-double-seventeen-abi.py --caller-object '$(LONG_DOUBLE_SEVENTEEN_CALLER)'
	@python3 tools/check-long-double-seventeen-roots.py --directory '$(CORPUS_DIR)' --controls
	@LONG_DOUBLE_SEVENTEEN_EVIDENCE='$(BUILD_DIR)/long-double-seventeen-evidence' python3 tools/check-long-double-seventeen.py --directory '$(CORPUS_DIR)' --probe '$(LONG_DOUBLE_SEVENTEEN_PROBE)'
	@LD_LIBRARY_PATH='$(TEST_LD_PATH)' $(APP_DIR)/testLong_double_seventeen$(EXE_EXTENSION)
check-long-double-seventeen-controls: $(LONG_DOUBLE_SEVENTEEN_PROBE) $(LONG_DOUBLE_SEVENTEEN_RAW)
	@LONG_DOUBLE_SEVENTEEN_CC='$(CC)' LONG_DOUBLE_SEVENTEEN_FLAGS='$(LIB_CFLAGS) $(INCLUDE)' LONG_DOUBLE_SEVENTEEN_LINK='$(TEST_LINK_FLAGS)' LONG_DOUBLE_SEVENTEEN_EVIDENCE='$(BUILD_DIR)/long-double-seventeen-evidence' \
	 python3 tools/check-long-double-seventeen-controls.py --probe '$(LONG_DOUBLE_SEVENTEEN_PROBE)' --raw-probe '$(LONG_DOUBLE_SEVENTEEN_RAW)' --caller-object '$(LONG_DOUBLE_SEVENTEEN_CALLER)' --object '$(OBJ_DIR)/elementary/long_double_seventeen.o' --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/long-double-seventeen-controls'
check-long-double-seventeen-state-focused: $(LONG_DOUBLE_SEVENTEEN_PROBE)
	@LONG_DOUBLE_SEVENTEEN_EVIDENCE='$(BUILD_DIR)/long-double-seventeen-evidence' python3 tools/check-long-double-seventeen.py --directory '$(CORPUS_DIR)' --probe '$(LONG_DOUBLE_SEVENTEEN_PROBE)' --native-only --state-repetitions 48
# Mandatory host preflight; ordinary default tests never start containers.
check-long-double-seventeen-oracle:
	@python3 tools/check-long-double-seventeen-oracle.py --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/long-double-seventeen-oracle'
	@python3 tools/check-long-double-seventeen-roots-oracle.py --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/long-double-seventeen-root-oracle'
	@python3 tools/prepare-long-double-seventeen.py --check
validate-long-double-seventeen-host:
	+$(MAKE) check-long-double-seventeen-oracle && $(MAKE) test

.PHONY: check-strict-build
TARGET_CONTRACT_ARGS ?=
.PHONY: check-target-contracts
check-target-contracts: ## Explicit cross-target contract gate (requires TARGET_CONTRACT_ARGS)
ifeq ($(strip $(TARGET_CONTRACT_ARGS)),)
	@echo 'Set TARGET_CONTRACT_ARGS; see tools/check-target-contracts.py --help' >&2
	@exit 2
else
	@python3 tools/check-target-contracts.py $(TARGET_CONTRACT_ARGS)
endif
check-strict-build: libver-gen prepare-corpora ## Compile the direct-source client without warning exceptions
	@python3 tools/check-strict-build.py --cc "$(CC)" --fp-flags="$(ARCH_FP_FLAGS)" --exe-suffix="$(EXE_EXTENSION)" --platform-libs="$(TEST_PLATFORM_LIBS)" --generated "$(GEN_DIR)" --work "$(BUILD_DIR)/strict-build"

# Rounded DD supplements preserve every historical corpus population.
LONG_DOUBLE_DD_BASIC := $(APP_DIR)/tools/probe-long-double-dd-basic$(EXE_EXTENSION)
LONG_DOUBLE_DD_CALLER := $(OBJ_DIR)/tools/probe-long-double-dd-basic.o
$(OBJ_DIR)/elementary/long_double_basic.o: LIB_CFLAGS += -fno-lto
$(LONG_DOUBLE_DD_CALLER): tools/probe-long-double-dd-basic.c src/elementary/long_double_basic.c src/elementary/long_double_bits.h src/elementary/long_double_scale_bits.h tests/fp_controls.h $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -fno-lto -c $< -MMD -MP -MF $@.d -o $@
$(LONG_DOUBLE_DD_BASIC): $(LONG_DOUBLE_DD_CALLER) $(OBJ_DIR)/elementary/long_double_basic.o $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fno-lto $(LONG_DOUBLE_DD_CALLER) $(OBJ_DIR)/elementary/long_double_basic.o $(TEST_LINK_FLAGS) -o $@
-include $(LONG_DOUBLE_DD_CALLER).d
.PHONY: check-long-double-dd prepare-long-double-dd-corpus
prepare-long-double-dd-corpus:
	@python3 tools/check-long-double-dd.py --corpus '$(CORPUS_DIR)/long-double-dd.json'
check-long-double-dd: $(LONG_DOUBLE_DD_BASIC) $(LONG_DOUBLE_NINE_PROBE) | prepare-long-double-dd-corpus
	@python3 tools/check-long-double-abi.py --object '$(OBJ_DIR)/elementary/long_double_basic.o'
	@python3 tools/check-long-double-abi.py --caller-object '$(LONG_DOUBLE_DD_CALLER)'
	@python3 tools/check-long-double-dd.py --basic '$(LONG_DOUBLE_DD_BASIC)' --nine '$(LONG_DOUBLE_NINE_PROBE)' --corpus '$(CORPUS_DIR)/long-double-dd.json'
.PHONY: check-long-double-dd-controls
check-long-double-dd-controls: $(LONG_DOUBLE_DD_BASIC) $(LONG_DOUBLE_NINE_PROBE)
	@LONG_DOUBLE_DD_CC='$(CC)' LONG_DOUBLE_DD_FLAGS='$(CFLAGS) $(INCLUDE)' LONG_DOUBLE_DD_LINK='$(TEST_LINK_FLAGS)' \
	 python3 tools/check-long-double-dd-controls.py --basic '$(LONG_DOUBLE_DD_BASIC)' --nine '$(LONG_DOUBLE_NINE_PROBE)' --corpus '$(CORPUS_DIR)/long-double-dd.json' --work '$(BUILD_DIR)/dd-four-controls'

.PHONY: check-four-force-flags
check-four-force-flags: $(APP_DIR)/$(STATIC_TARGET)
	@python3 tools/check-four-force-flags.py --archive '$(APP_DIR)/$(STATIC_TARGET)' --work '$(BUILD_DIR)/four-force-flags' --cc '$(CC)' --flags='$(LIB_CFLAGS) $(INCLUDE)' --link='$(TEST_LINK_FLAGS)'

# Focused all-twelve error/gamma assurance; retained references need no engine.
ERROR_GAMMA_PROBE := $(APP_DIR)/tools/probe-error-gamma$(EXE_EXTENSION)
ERROR_GAMMA_CALLER := $(OBJ_DIR)/tools/probe-error-gamma.o
$(ERROR_GAMMA_CALLER): tools/probe-error-gamma.c tools/long_double_seventeen_probe_input.h src/elementary/long_double_seventeen.c $(wildcard src/elementary/long_double_*.h) tests/long_double_seventeen_abi.h tests/fp_controls.h $(FLAGS_STAMP) | $(LIBVER_GEN)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDE) -fno-lto -c $< -MMD -MP -MF $@.d -o $@
$(ERROR_GAMMA_PROBE): $(ERROR_GAMMA_CALLER) $(APP_DIR)/$(STATIC_TARGET) $(FLAGS_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fno-lto $(ERROR_GAMMA_CALLER) $(APP_DIR)/$(STATIC_TARGET) $(TEST_LINK_FLAGS) -o $@
-include $(ERROR_GAMMA_CALLER).d
.PHONY: check-error-gamma check-error-gamma-oracle
check-error-gamma: $(ERROR_GAMMA_PROBE)
	@python3 tools/check-long-double-seventeen-abi.py --caller-object '$(ERROR_GAMMA_CALLER)'
	@ERROR_GAMMA_CC='$(CC)' ERROR_GAMMA_FLAGS='$(LIB_CFLAGS) $(INCLUDE)' ERROR_GAMMA_LINK='$(TEST_LINK_FLAGS)' ERROR_GAMMA_CALLER='$(ERROR_GAMMA_CALLER)' ERROR_GAMMA_ARCHIVE='$(APP_DIR)/$(STATIC_TARGET)' python3 tools/check-error-gamma.py --directory '$(CORPUS_DIR)' --probe '$(ERROR_GAMMA_PROBE)' --work '$(BUILD_DIR)/error-gamma-check' --controls
check-error-gamma-oracle:
	@python3 tools/check-error-gamma.py --directory '$(CORPUS_DIR)' --work '$(BUILD_DIR)/error-gamma-oracle' --oracle

# check-planted reaches its parts as prerequisites, not as members of
# TEST_GATES, so they do not inherit the corpus preparation ordering above.
# Several build their own hash probe and read the corpus directory, where on a
# fresh clone the prepared corpora (fdim.corpus, for one) are absent until the
# preparation has run; a warm tree hides that.
$(CHECK_PLANTED_PARTS): | prepare-corpora
