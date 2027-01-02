-- A CD drive that never answers: its interrupt stays away. Run with any fixture over PCdrv, which has to start all
-- the same after the 15 seconds the drive gets (FileLoaderArchive::watchDrive).
local ffi = require 'ffi'
local mask = ffi.cast('uint32_t*', PCSX.getScratchPtr() + 0x1074)
listener = PCSX.Events.createEventListener('GPU::Vsync', function() mask[0] = bit.band(mask[0], bit.bnot(4)) end)
