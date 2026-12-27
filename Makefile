# Builds os/, apps/ and, later, every tool in tools/<name>/.
SUBDIRS := $(patsubst %/Makefile,%,$(wildcard os/Makefile apps/Makefile programs/Makefile tools/*/Makefile))

.PHONY: all size run test clean $(SUBDIRS)

all: $(SUBDIRS)

$(SUBDIRS):
	$(MAKE) -C $@

size: all
	scripts/size.sh

run: all
	$(MAKE) -C os run

test: all
	scripts/size.sh
	scripts/test.py

clean:
	rm -rf build
