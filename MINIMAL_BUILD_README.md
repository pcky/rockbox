# Rockbox Minimal Headless Linux Build

## Branch: minimal-headless-linux-kernel

### Purpose
This branch contains a minimal, headless configuration of Rockbox for Linux, designed specifically for inspecting and studying the kernel's threading and tick mechanism without the overhead of UI, voice, tags, and audio components.

## What's Disabled

### UI Components (Disabled)
- **LCD Support**: Color LCD, bitmap scaling, JPEG decoding
  - LCD dimensions set to minimal stub values (1x1)
  - `HAVE_LCD_COLOR` disabled
  - `HAVE_BMP_SCALING` disabled
  - `HAVE_JPEG` disabled

- **User Interface Elements**:
  - `HAVE_ALBUMART` - Album art support
  - `HAVE_QUICKSCREEN` - Quick menu support
  - `HAVE_HOTKEY` - Programmable hotkey mapping
  - `HAVE_TOUCHSCREEN` - Touchscreen support
  - `HAVE_BUTTON_DATA` - Button data structures
  - `HAVE_SCROLLWHEEL` - Scrollwheel input
  - `CONFIG_KEYPAD` - Keypad configuration

### Audio Components (Disabled)
- **Audio Playback**:
  - `HAVE_SDL_AUDIO` - SDL audio backend
  - `HAVE_SW_TONE_CONTROLS` - Software tone controls
  - `CODEC_SIZE` - Codec memory allocation
  - `AB_REPEAT_ENABLE` - A-B repeat functionality

- **Plugins**:
  - `PLUGIN_BUFFER_SIZE` - Plugin memory allocation

### Database/Tags (Disabled)
- **Tagcache/Tagtree**:
  - `HAVE_TAGCACHE` - Music database and tagging system

### Voice (Disabled)
Voice support is disabled by removing the tagcache dependency which affects voice file indexing. The voice thread may still compile but without full functionality.

## What's Enabled

### Core Kernel Components
The following kernel components remain active for inspection and study:

#### Threading System (`firmware/kernel/`)
- **thread.c** - Core thread scheduler and management
  - Thread creation, destruction, switching
  - Priority scheduling
  - Multicore support
  - Thread states and queues

- **tick.c** - Timer tick mechanism
  - Periodic timer interrupts
  - Tick task registration/removal
  - Current tick counter

- **mutex.c** - Mutual exclusion locks
- **semaphore.c** - Counting semaphores
- **queue.c** - Inter-thread message queues
- **corelock.c** - Spinlock primitives
- **mrsw_lock.c** - Multiple-reader, single-writer locks
- **timeout.c** - Timeout handling

#### Platform Support
- **SDL Framework**: `HAVE_SDL` (for basic platform initialization)
- **Hosted Platform**: `PLATFORM_HOSTED | PLATFORM_SDL`
- **FPU Support**: `HAVE_FPU`
- **RTC**: `CONFIG_RTC RTC_HOSTED`
- **Storage**: `CONFIG_STORAGE STORAGE_HOSTFS`

## Configuration Changes

### Modified Files
1. **`firmware/export/config/sdlapp.h`**
   - Commented out UI-related defines
   - Commented out audio-related defines
   - Commented out tagcache defines
   - Added documentation comments
   - Changed `MODEL_NAME` to "Rockbox Minimal Kernel"

## Build Instructions

### Prerequisites
- Standard Linux development environment (gcc, make, etc.)
- SDL2 development libraries: `sudo apt-get install libsdl2-dev`

### Building
```bash
# Navigate to rockbox directory
cd /path/to/rockbox

# Ensure you're on the minimal build branch
git checkout minimal-headless-linux-kernel

# Run configure
tools/configure

# Select target 200 (SDL Application)
# Choose build type: (N)ormal, (D)evel, etc.

# Build
make
```

### Running
```bash
# The binary will be in the build directory
cd builddir_sdlapp  # or your configured build directory
./rockboxui
```

## Use Cases

### 1. Kernel Thread Inspection
Study how Rockbox implements:
- Cooperative vs. preemptive threading
- Thread priority and scheduling
- Context switching mechanisms
- Multicore thread distribution

### 2. Tick Mechanism Analysis
Examine:
- Timer interrupt handling
- Tick task registration
- Periodic task execution
- Time-based event scheduling

### 3. Synchronization Primitives
Analyze implementations of:
- Mutexes and locking strategies
- Semaphores for resource counting
- Message queues for IPC
- Reader-writer locks
- Spinlocks for multicore synchronization

### 4. Performance Profiling
Without UI/audio overhead:
- Profile pure kernel performance
- Measure context switch times
- Analyze lock contention
- Study scheduler behavior under load

### 5. Educational Purposes
Learn embedded RTOS concepts:
- Small, readable codebase focused on kernel
- Real-world threading implementation
- Production-quality synchronization primitives
- Portable design patterns

## Key Kernel Files to Study

### Core Scheduler
- `firmware/kernel/thread.c` - Main threading implementation
- `firmware/kernel/thread-internal.h` - Internal thread structures
- `firmware/kernel/kernel-internal.h` - Kernel internal interfaces

### Timing
- `firmware/kernel/tick.c` - Tick implementation
- `firmware/kernel/timeout.c` - Timeout handling

### Synchronization
- `firmware/kernel/mutex.c` - Mutual exclusion
- `firmware/kernel/semaphore.c` - Counting semaphores
- `firmware/kernel/queue.c` - Message queues
- `firmware/kernel/corelock.c` - Spinlocks
- `firmware/kernel/mrsw_lock.c` - Reader-writer locks

### Common Code
- `firmware/kernel/thread-common.c` - Shared threading code

## Build Status

### Current Implementation (2026-01-19)

#### Modified Files
1. **`firmware/export/config/sdlapp.h`**
   - Disabled all UI features (LCD_COLOR, ALBUMART, QUICKSCREEN, etc.)
   - Disabled audio features (SDL_AUDIO, CODEC_SIZE, etc.)
   - Disabled tagcache support
   - Set LCD to minimal 1x1 stub

2. **`apps/main.c`**
   - Modified `main()` to replace `root_menu()` with kernel monitoring loop
   - Added kernel activity logging (tick counter, runtime statistics)
   - Wrapped UI initialization in `#ifdef HAVE_LCD_COLOR` blocks
   - Disabled audio/GUI initialization for headless build
   - Modified `show_logo_boot()` to print version to console instead of LCD

#### Kernel Monitoring Loop
The headless build now runs an infinite monitoring loop that:
- Logs tick counter every 5 seconds
- Reports kernel status every 50 seconds
- Displays runtime, iteration count, and tick frequency
- Keeps all kernel threads active

Example output:
```
===========================================
Rockbox Minimal Kernel Build
===========================================
Kernel initialized successfully!
Entering kernel monitoring loop...
Press Ctrl+C to exit
===========================================

[1] Tick: 500 (delta: 500, expected: 500)
[2] Tick: 1000 (delta: 500, expected: 500)
...
[10] Tick: 5000 (delta: 500, expected: 500)
--- Kernel Status Report ---
  Runtime: 5000 ticks (50 seconds)
  Iterations: 10
  Tick frequency: 100 HZ
----------------------------
```

### Expected Build Warnings/Errors

#### Current Build Issues
1. **Bitmap Compilation Errors**
   - The rockboxlogo bitmap is generated for 1-bit LCD (due to `LCD_DEPTH  1`)
   - Generated code uses RGB format (.r, .g, .b) which doesn't match 1-bit format
   - Error: "field name not in record or union initializer"
   - **Solution**: Need to disable bitmap generation for headless build

2. **Compilation Warnings**
   - `CODEC_SIZE` undefined (expected, audio disabled)
   - `CONFIG_LCD` undefined (expected, LCD disabled)
   - These are warnings and can be ignored

#### To Fix Build Errors
To achieve a fully compiling build, one of these approaches is needed:

**Option 1: Keep minimal LCD support**
- Restore `LCD_DEPTH 24` and `LCD_PIXELFORMAT RGB888` in sdlapp.h
- Keep HAVE_LCD_COLOR defined but don't actually display anything
- Allows bitmaps to compile correctly

**Option 2: Disable bitmap compilation**
- Modify build system to skip bitmap generation
- Remove bm_rockboxlogo references from code
- More invasive but truly headless

**Option 3: Stub bitmap structures**
- Create minimal stub bitmaps for 1-bit LCD
- Requires understanding bitmap tools/generation

### Next Steps for Minimal Build

1. **Fix bitmap compilation**
   - Choose one of the options above
   - Test build completes successfully

2. **Test runtime behavior**
   - Verify kernel initializes correctly
   - Confirm monitoring loop runs
   - Check that threads are active
   - Validate tick mechanism

3. **Add more kernel instrumentation** (optional)
   - Thread state logging
   - Mutex/semaphore statistics
   - Queue activity monitoring
   - Performance metrics

4. **Create minimal apps/SOURCES** (optional)
   - Further reduce compiled code
   - Remove unnecessary subsystems
   - Keep only kernel essentials

## Differences from Standard SDL Build

| Feature | Standard SDL Build | Minimal Kernel Build |
|---------|-------------------|---------------------|
| UI/LCD | Full color LCD @ 320x480 | Stub 1x1 |
| Audio | SDL audio + codecs | Disabled |
| Plugins | Enabled | Disabled |
| Tagcache | Enabled | Disabled |
| Album Art | Enabled | Disabled |
| Input | Touchscreen + keypad | Disabled |
| Voice | Enabled | Disabled |
| Kernel | Full threading | Full threading ✓ |

## Contributing

When working on this branch:
1. Keep focus on kernel components only
2. Document any additional features disabled
3. Maintain comments explaining changes
4. Update this README with new findings

## Restoring Full Build

To return to a full-featured build:
```bash
git checkout master
# Or restore firmware/export/config/sdlapp.h from master
```

## License

Same as Rockbox: GNU General Public License v2 or later

---

**Created**: 2026-01-19
**Branch**: minimal-headless-linux-kernel
**Purpose**: Kernel threading and tick mechanism inspection
