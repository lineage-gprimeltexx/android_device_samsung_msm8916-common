/*
 * Copyright (c) 2017 The LineageOS Project
 * Copyright (C) 2017 Martin Bouchet.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *	  http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>

#include <hardware/hardware.h>
#include <hardware/sensors.h>

struct wrapped_device {
    sensors_poll_device_1_t hal;
    sensors_poll_device_1_t *vendor;
};

// Samsung's HAL is single-instance. A rejected second open must leave it intact.
static atomic_flag in_use = ATOMIC_FLAG_INIT;

static int sensors_list_get(struct sensors_module_t *module, const struct sensor_t **list) {
    (void)module;
    const hw_module_t *raw = NULL;
    if (hw_get_module_by_class(SENSORS_HARDWARE_MODULE_ID, "vendor", &raw) != 0)
        return 0;
    struct sensors_module_t *vendor = (struct sensors_module_t *)raw;
    return vendor->get_sensors_list(vendor, list);
}

static int wrapper_close(hw_device_t *dev) {
    if (!dev)
        return -EINVAL;
    struct wrapped_device *wrapper = (struct wrapped_device *)dev;
    hw_device_t *original = &wrapper->vendor->common;
    int result = original->close(original);
    free(wrapper);
    atomic_flag_clear(&in_use);
    return result;
}

static int wrapper_activate(struct sensors_poll_device_t *dev, int handle, int enabled) {
    sensors_poll_device_1_t *vendor = ((struct wrapped_device *)dev)->vendor;
    return vendor->activate(&vendor->v0, handle, enabled);
}

static int wrapper_delay(struct sensors_poll_device_t *dev, int handle, int64_t ns) {
    sensors_poll_device_1_t *vendor = ((struct wrapped_device *)dev)->vendor;
    return vendor->setDelay(&vendor->v0, handle, ns);
}

static int wrapper_poll(struct sensors_poll_device_t *dev, sensors_event_t *data, int count) {
    sensors_poll_device_1_t *vendor = ((struct wrapped_device *)dev)->vendor;
    return vendor->poll(&vendor->v0, data, count);
}

static int wrapper_batch(sensors_poll_device_1_t *dev, int handle, int flags,
                         int64_t ns, int64_t timeout) {
    sensors_poll_device_1_t *vendor = ((struct wrapped_device *)dev)->vendor;
    if (vendor->common.version >= SENSORS_DEVICE_API_VERSION_1_0 && vendor->batch)
        return vendor->batch(vendor, handle, flags, ns, timeout);
    if (timeout || flags)
        return -EINVAL;
    return wrapper_delay(&dev->v0, handle, ns);
}

static int wrapper_flush(sensors_poll_device_1_t *dev, int handle) {
    sensors_poll_device_1_t *vendor = ((struct wrapped_device *)dev)->vendor;
    if (vendor->common.version < SENSORS_DEVICE_API_VERSION_1_0 || !vendor->flush)
        return -EINVAL;
    return vendor->flush(vendor, handle);
}

static int sensors_module_open(const hw_module_t *module, const char *id, hw_device_t **device) {
    if (!device)
        return -EINVAL;
    *device = NULL;
    if (atomic_flag_test_and_set(&in_use))
        return -EBUSY;

    const hw_module_t *raw = NULL;
    struct wrapped_device *wrapper = NULL;
    int ret = hw_get_module_by_class(SENSORS_HARDWARE_MODULE_ID, "vendor", &raw);
    if (ret)
        goto fail;
    wrapper = calloc(1, sizeof(*wrapper));
    if (!wrapper) {
        ret = -ENOMEM;
        goto fail;
    }
    hw_device_t *original = NULL;
    ret = raw->methods->open(raw, id, &original);
    if (ret || !original) {
        if (!ret)
            ret = -ENODEV;
        goto fail;
    }

    wrapper->vendor = (sensors_poll_device_1_t *)original;
    sensors_poll_device_1_t *hal = &wrapper->hal;
    hal->common.tag = HARDWARE_DEVICE_TAG;
    hal->common.version = SENSORS_DEVICE_API_VERSION_1_3;
    hal->common.module = (hw_module_t *)module;
    hal->common.close = wrapper_close;
    hal->activate = wrapper_activate;
    hal->setDelay = wrapper_delay;
    hal->poll = wrapper_poll;
    hal->batch = wrapper_batch;
    hal->flush = wrapper_flush;
    *device = &hal->common;
    return 0;

fail:
    free(wrapper);
    atomic_flag_clear(&in_use);
    return ret;
}

struct hw_module_methods_t sensors_module_methods = {
	.open = sensors_module_open
};

struct sensors_module_t HAL_MODULE_INFO_SYM __attribute__ ((visibility("default"))) = {
	.common = {
		.tag = HARDWARE_MODULE_TAG,
		.version_major = 1,
		.version_minor = 0,
		.id = SENSORS_HARDWARE_MODULE_ID,
		.name = "Samsung Sensors HAL Wrapper",
		.author = "Martin Bouchet (tincho5588@gmail.com)",
		.methods = &sensors_module_methods,
	},
	.get_sensors_list = sensors_list_get
};
