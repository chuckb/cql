# CQL - embedded SQL helpers for SQLite
# Targets: vendor (fetch amalgamation), build test, run test. Default: build + run tests.

SQLITE_VERSION := 3510300
SQLITE_YEAR    := 2025
SQLITE_AMAL    := sqlite-amalgamation-$(SQLITE_VERSION)
SQLITE_URL     := https://www.sqlite.org/$(SQLITE_YEAR)/$(SQLITE_AMAL).zip
VENDOR         := vendor
TEST_DIR       := test
TEST_SRC       := $(TEST_DIR)/test.c
TEST_BIN       := $(TEST_DIR)/test
CQL_HEADER     := cql.h

# Need sqlite3.c in vendor to build. If missing, download and unpack the amalgamation.
VENDOR_SQLITE3 := $(VENDOR)/sqlite3.c

.PHONY: vendor build test run-tests all clean

all: build run-tests

# Ensure vendor has the amalgamation (download + unzip only if sqlite3.c missing)
vendor: $(VENDOR_SQLITE3)

$(VENDOR_SQLITE3):
	@mkdir -p $(VENDOR)
	@echo "Downloading SQLite amalgamation $(SQLITE_VERSION)..."; \
	if command -v curl >/dev/null 2>&1; then \
		curl -sSfL -o $(VENDOR)/$(SQLITE_AMAL).zip "$(SQLITE_URL)"; \
	elif command -v wget >/dev/null 2>&1; then \
		wget -q -O $(VENDOR)/$(SQLITE_AMAL).zip "$(SQLITE_URL)"; \
	else \
		echo "Need curl or wget to download SQLite."; exit 1; \
	fi && \
	(cd $(VENDOR) && unzip -o -q $(SQLITE_AMAL).zip && \
	 cp $(SQLITE_AMAL)/sqlite3.c $(SQLITE_AMAL)/sqlite3.h . && \
	 rm -rf $(SQLITE_AMAL) $(SQLITE_AMAL).zip) && \
	echo "SQLite amalgamation ready in $(VENDOR)/"

# Build the test binary (depends on vendor so amalgamation is fetched first)
build: vendor $(TEST_BIN)

$(TEST_BIN): $(TEST_SRC) $(CQL_HEADER) $(VENDOR_SQLITE3)
	$(CC) -I $(VENDOR) -o $(TEST_BIN) $(TEST_SRC) $(VENDOR_SQLITE3) -lpthread -ldl

# Run the unit test; exit code is the test exit code (0 = pass)
test: run-tests
run-tests: build
	@./$(TEST_BIN); exit $$?

clean:
	rm -f $(TEST_BIN)
