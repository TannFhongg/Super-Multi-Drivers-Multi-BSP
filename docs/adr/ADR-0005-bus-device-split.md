# ADR-0005 — Bus/device split for SPI and I2C

- **Status:** Accepted
- **Date:** 2026-12-18
- **Phase:** P0 (API v0.1 freeze)

## Context

A bus (SPI/I2C peripheral) is shared by several devices with different modes,
clock limits, addresses and chip-select lines. Re-initialising the bus for each
device is wasteful and racy; drivers need a per-transfer device descriptor.

## Decision

- **SPI:** `mdrv_spi_bus_t` owns the peripheral config (mode, bit order, frame
  size, `max_sck_hz`, transfer engine, DMA, callback). `mdrv_spi_device_t` is a
  small descriptor {mode, bit_order, max_sck_hz (0 = bus limit), `cs` hook,
  `cs_ctx`}. `mdrv_spi_bus_init` configures the bus once; `mdrv_spi_transfer*`
  take a device; CS is asserted before the first frame and released in the
  terminal callback path (also error/abort). The driver may reprogram the
  prescaler per device when the device limit is lower, without re-init.
- **I2C:** `mdrv_i2c_bus_t` owns speed class, SCL frequency, engine, DMA,
  callback. `mdrv_i2c_device_t` = {7-bit address, optional timeout override}.
  `mdrv_i2c_write_read` issues a repeated START; one zero length = plain
  read/write.
- Bus handles and device descriptors are caller-owned; the device descriptor
  must outlive an async transfer.

## Consequences

Changing device does not re-init the bus. CS and address handling stay out of
the portable state machine. Alternative (flat per-transfer config) was rejected
because it re-validates and re-programs the bus on every call and hides CS.
