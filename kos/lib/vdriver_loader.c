// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2025-2026 Aymeric Wibo

#include "vdriver_loader.h"

#include <umber.h>

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <dlfcn.h>

static umber_class_t const* cls = NULL;

static char* vdriver_path = NULL;
static uint64_t cur_vid_slice = 0;
static size_t vdriver_count = 0;
static vdriver_t** vdrivers = NULL;

static void strfree(char** str) {
	if (str != NULL) {
		free(*str);
	}
}

void vdriver_loader_init(void) {
	assert(cls == NULL);
	cls = umber_class_new("aqua.kos.vdriver_loader", UMBER_LVL_INFO, "VDRIVER loader.");

	assert(vdrivers == NULL);
	assert(vdriver_count == 0);
	assert(cur_vid_slice == 0);

	LOG_V(cls, "VDRIVER loader init.");
}

static void update_vdriver_path(void) {
	// This function exists so we don't have to do this in vdriver_loader_init().
	// This is because vdriver_loader_init() may be called by an __attribute__((constructor)) function.
	// In this case, the VDRIVER_PATH environment variable will be read at construction, not allowing the program to configure this.

	if (vdriver_path != NULL) {
		return;
	}

	vdriver_path = getenv(VDRIVER_PATH_ENVVAR);

	if (vdriver_path != NULL) {
		vdriver_path = strdup(vdriver_path);
		assert(vdriver_path != NULL);
	}

	else {
		char* const prefix = getenv(
#if defined(__APPLE__)
			"DY" // dyld(1) doesn't recognize `LD_LIBRARY_PATH`.
#endif
			"LD_LIBRARY_PATH"
		);

		if (prefix == NULL) {
			vdriver_path = strdup("/usr/local/lib/" DEFAULT_VDRIVER_PATH);
			assert(vdriver_path != NULL);
		}

		else {
			// Go through all entries in LD_LIBRARY_PATH.

			char* __attribute__((cleanup(strfree))) prefix_copy = strdup(prefix);
			assert(prefix_copy != NULL);

			vdriver_path = strdup("");
			assert(vdriver_path != NULL);

			char* rest = prefix_copy;
			char* dir;

			while ((dir = strsep(&rest, ":")) != NULL) {
				if (*dir == '\0') {
					continue;
				}

				char* const prev = vdriver_path;
				asprintf(&vdriver_path, "%s%s/%s:", prev, dir, DEFAULT_VDRIVER_PATH);
				assert(vdriver_path != NULL);
				free(prev);
			}

			char* const prev = vdriver_path;
			asprintf(&vdriver_path, "%s/usr/local/lib/%s", prev, DEFAULT_VDRIVER_PATH);
			assert(vdriver_path != NULL);
			free(prev);
		}
	}
}

static vdriver_t* load_from_path(
	char const* path,
	uint64_t host_id,
	kos_notif_cb_t notif_cb,
	void* notif_data,
	vdriver_write_ptr_t write_ptr
) {
	LOG_V(cls, "Trying to load VDRIVER from path: %s", path);
	void* const lib = dlopen(path, RTLD_LAZY);

	if (lib == NULL) {
		LOG_E(cls, "Failed to load VDRIVER: dlopen(\"%s\"): %s", path, dlerror());
		return NULL;
	}

	dlerror(); // Clear last error message.

	LOG_V(cls, "Loading VDRIVER symbol.", path);
	vdriver_t* const vdriver = dlsym(lib, "VDRIVER");

	if (vdriver == NULL) {
		LOG_E(cls, "Failed to load VDRIVER 'VDRIVER' symbol: %s", dlerror());
		dlclose(lib);
		return NULL;
	}

	LOG_V(cls, "Allocating VID slice for VDRIVER.", path);

	assert(cur_vid_slice < UINT32_MAX);

	vdriver->vdev_id_lo = cur_vid_slice << 32;
	vdriver->vdev_id_hi = ((cur_vid_slice + 1) << 32) - 1;

	cur_vid_slice++;

	// Set other values on VDRIVER.

	vdriver->host_id = host_id;
	vdriver->notif_cb = notif_cb;
	vdriver->notif_data = notif_data;
	vdriver->lib = lib;
	vdriver->write_ptr = write_ptr;

	LOG_V(cls, "Call init function on VDRIVER, if it exists.", path);

	if (vdriver->init != NULL) {
		vdriver->init();
	}

	LOG_I(cls, "VDRIVER loaded from '%s' (VID slice [0x%" PRIx64 ", 0x%" PRIx64 "]).", path, vdriver->vdev_id_lo, vdriver->vdev_id_hi);

	// Store the VDRIVER in the global array.

	vdrivers = realloc(vdrivers, (vdriver_count + 1) * sizeof *vdrivers);
	assert(vdrivers != NULL);
	vdrivers[vdriver_count++] = vdriver;

	return vdriver;
}

/*
 * Finds an already-loaded local VDRIVER by its spec.
 *
 * This is necessary as we only want one local VDRIVER of a given spec to be loaded in our address space at once.
 *
 * @param spec The spec.
 * @param spec_len The length of {@ref spec}.
 * @returns The found VDRIVER of spec {@ref spec} or NULL if none was found.
 */
static vdriver_t* find_loaded_by_spec(char const* spec, size_t spec_len) {
	for (size_t i = 0; i < vdriver_count; i++) {
		vdriver_t* const vdriver = vdrivers[i];

		if (strlen(vdriver->spec) == spec_len && strncmp(vdriver->spec, spec, spec_len) == 0) {
			return vdriver;
		}
	}

	return NULL;
}

/*
 * Wrapper around VDRIVER's probe() function.
 *
 * This just prints an error message and returns if the VDRIVER doesn't implement a probe() function.
 *
 * @param vdriver The VDRIVER we wanna call the probe() function of.
 */
static void probe(vdriver_t* vdriver) {
	if (vdriver->probe == NULL) {
		LOG_E(cls, "VDRIVER '%s' doesn't implement a probe function.", vdriver->spec);
		return;
	}

	LOG_V(cls, "Probing VDRIVER for '%s' VDEVs.", vdriver->spec);
	vdriver->probe();
}

void vdriver_loader_req_local_vdev(
	char const* spec,
	uint64_t host_id,
	kos_notif_cb_t notif_cb,
	void* notif_data,
	vdriver_write_ptr_t write_ptr
) {
	update_vdriver_path();
	LOG_V(cls, "Trying to find local VDRIVER providing spec \"%s\" (VDRIVER_PATH=%s).", spec, vdriver_path);

	// If we already have a VDRIVER loaded that matches the spec, just call it's probe() function.

	vdriver_t* vdriver = find_loaded_by_spec(spec, strlen(spec));

	if (vdriver != NULL) {
		probe(vdriver);
		return;
	}

	// Otherwise, look for one in VDRIVER_PATH.

	char* __attribute__((cleanup(strfree))) path_copy_orig = strdup(vdriver_path);
	assert(path_copy_orig != NULL);

	char* path_copy = path_copy_orig;
	char* tok;

	while ((tok = strsep(&path_copy, ":")) != NULL) {
		char* __attribute__((cleanup(strfree))) candidate = NULL;
		asprintf(&candidate, "%s/%s.vdriver", tok, spec);
		assert(candidate != NULL);

		if (access(candidate, F_OK) != 0) {
			continue;
		}

		vdriver = load_from_path(candidate, host_id, notif_cb, notif_data, write_ptr);

		if (vdriver != NULL) {
			probe(vdriver);
			return;
		}
	}
}

void vdriver_loader_vdev_local_inventory(
	uint64_t host_id,
	kos_notif_cb_t notif_cb,
	void* notif_data
) {
	update_vdriver_path();
	LOG_V(cls, "Taking inventory of all VDEVs available on the system (VDRIVER_PATH=%s).", vdriver_path);

	char* __attribute__((cleanup(strfree))) path_copy_orig = strdup(vdriver_path);
	assert(path_copy_orig != NULL);

	char* path_copy = path_copy_orig;
	char* tok;

	while ((tok = strsep(&path_copy, ":")) != NULL) {
		LOG_V(cls, "Taking inventory in '%s'.", tok);

		DIR* const dir = opendir(tok);

		if (dir == NULL) {
			LOG_W(cls, "opendir(\"%s\"): %s", tok, strerror(errno));
			continue;
		}

		struct dirent* ent;

		while ((ent = readdir(dir)) != NULL) {
			if (ent->d_type != DT_REG) {
				continue;
			}

			// Skip if wrong extension.

			size_t const name_len = strlen(ent->d_name);
			size_t const ext_len = strlen(VDRIVER_EXT);

			if (name_len <= ext_len || strcmp(ent->d_name + name_len - ext_len, VDRIVER_EXT) != 0) {
				continue;
			}

			// Skip this one if we already have a local VDRIVER loaded providing this spec.

			if (find_loaded_by_spec(ent->d_name, name_len - ext_len) != NULL) {
				continue;
			}

			// Try to load.

			char* __attribute__((cleanup(strfree))) candidate = NULL;
			asprintf(&candidate, "%s/%s", tok, ent->d_name);
			assert(candidate != NULL);

			vdriver_t* const vdriver = load_from_path(candidate, host_id, notif_cb, notif_data, NULL);

			if (vdriver != NULL) {
				probe(vdriver);
			}
		}

		closedir(dir);
	}
}

vdriver_t* vdriver_loader_find_loaded_by_vid(vid_t vid) {
	LOG_V(cls, "Trying to find VDRIVER associated with VDEV ID %" PRIu64 ".", vid);

	for (size_t i = 0; i < vdriver_count; i++) {
		vdriver_t* const vdriver = vdrivers[i];

		if (vid >= vdriver->vdev_id_lo && vid <= vdriver->vdev_id_hi) {
			LOG_V(cls, "Found VDRIVER '%s' for VDEV ID %" PRIu64 ".", vdriver->spec, vid);
			return vdriver;
		}
	}

	LOG_V(cls, "Could not find VDRIVER for VDEV ID %" PRIu64 ".", vid);
	return NULL;
}
