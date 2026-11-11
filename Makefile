# Developer driver. Every target runs inside the portable Docker build image so
# the host needs only docker + make. Artifacts (the .deb) land in ./dist.
#
#   make image     build the dev/build container image
#   make openhome  build the pinned OpenHome submodules (ohNet, ohNetGenerated)
#   make build     configure + compile the daemon (meson/ninja) in the container
#   make deb       build the Debian package -> ./dist/
#   make shell     interactive shell in the build container
#   make test      run the unit tests
#   make clean     remove build output
#   make distclean also remove the OpenHome submodule build output

CODENAME   ?= trixie
IMAGE      ?= openhome-pipewire-dev-$(CODENAME)
PWD_DIR    := $(shell pwd)
UIDGID     := $(shell id -u):$(shell id -g)

# Mount the repo, run as the host user so artifacts aren't root-owned.
DOCKER_RUN = docker run --rm -t \
	-v $(PWD_DIR):/work -w /work \
	--user $(UIDGID) \
	-e HOME=/tmp \
	$(IMAGE)

.PHONY: image openhome build test deb shell clean distclean

image:
	docker build -t $(IMAGE) --build-arg DEBIAN_CODENAME=$(CODENAME) -f docker/Dockerfile docker

openhome: image
	$(DOCKER_RUN) bash scripts/build-openhome.sh

build: openhome
	$(DOCKER_RUN) bash -c '{ [ -f build/build.ninja ] || meson setup build; } && ninja -C build'

test: build
	$(DOCKER_RUN) meson test -C build --print-errorlogs

deb: openhome
	mkdir -p dist
	rm -f dist/*.deb
	# Mount the repo at /work/src so the .deb lands in the writable /work.
	docker run --rm -t \
		-v $(PWD_DIR):/work/src -w /work/src \
		--user $(UIDGID) -e HOME=/tmp \
		$(IMAGE) \
		bash -c 'dpkg-buildpackage -rfakeroot -us -uc -b && cp /work/*.deb /work/src/dist/'
	@ls -1 dist/*.deb 2>/dev/null || echo "no .deb produced"

shell: image
	docker run --rm -it -v $(PWD_DIR):/work -w /work --user $(UIDGID) -e HOME=/tmp $(IMAGE) bash

clean:
	rm -rf build dist

distclean: clean
	rm -rf third_party/ohNet/Build third_party/ohNetGenerated/Build
