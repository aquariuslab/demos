.PHONY: all water beach brot fluid test

all: water beach brot fluid

water:
	cd water && npm ci --ignore-scripts --no-audit --no-fund && npm run build

beach:
	cd beach && npm ci --ignore-scripts --no-audit --no-fund && npm run build

brot:
	cd brot && npm ci --ignore-scripts --no-audit --no-fund && npm run build

fluid:
	cd fluid && python3 build.py --prebuilt

test:
	cd fluid && python3 build.py --prebuilt
