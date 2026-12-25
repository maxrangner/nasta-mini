#include "unity.h"

#include <string.h>
#include <initializer_list>

#include "display.h"
#include "settings_storage.h"
#include "system_manager.h"
#include "event_log.h"

static constexpr UBaseType_t kHostQueueCapacity = 10;
static constexpr size_t kHostQueueItemSize =
    sizeof(NetworkState) > sizeof(SystemEvent) ? sizeof(NetworkState) : sizeof(SystemEvent);
static_assert(sizeof(ModeRequest) <= kHostQueueItemSize && sizeof(NetworkCommand) <= kHostQueueItemSize,
              "the host queue's items are too small");

struct HostQueue {
    UBaseType_t item_size = 0;
    UBaseType_t queue_length = 0;
    UBaseType_t count = 0;
    uint8_t items[kHostQueueCapacity][kHostQueueItemSize] {};
};

static DeviceSettings loaded_settings_stub {};
static Queues test_queues {};
static SystemManager* system_manager = nullptr;
static Display test_display {};
static DisplayState last_display_state {};
static DisplayAnimation last_animation = DisplayAnimation::NONE;
static uint32_t ripple_count = 0;
static TickType_t fake_tick = 0;
static uint32_t saved_setup_failure = 0;
static bool save_settings_result = true;
extern BootSummary g_stub_boots[8];
extern size_t g_stub_boot_count;

struct SystemManagerHostTestAccess {
    static void startRuntime(SystemManager& system_manager) {
        system_manager.startRuntime();
    }

    static void handleEvent(SystemManager& system_manager, const SystemEvent& system_event) {
        system_manager.handleSystemEvent(system_event);
    }

    static DisplayState buildDisplayState(const SystemManager& system_manager) {
        return system_manager.buildDisplayState();
    }

    static void updateScreen(SystemManager& system_manager) {
        system_manager.updateNight(xTaskGetTickCount());
        system_manager.updateScreen(xTaskGetTickCount());
    }

    static void readNetworkState(SystemManager& system_manager) {
        system_manager.readNetworkState();
    }

    static uint32_t modeId(const SystemManager& system_manager) {
        return system_manager.mode_id_;
    }

    static void checkSetupTimeout(SystemManager& system_manager) {
        system_manager.checkSetupTimeout(xTaskGetTickCount());
    }

    static void checkLeaveSetup(SystemManager& system_manager) {
        system_manager.checkLeaveSetup(xTaskGetTickCount());
    }
};

static DeviceSettings makeValidSettings() {
    DeviceSettings settings {};
    settings.setup.needs_setup = false;
    settings.wifi.ssid[0] = 'A';
    settings.site.site_id = 1;
    settings.startup_direction = 1;
    settings.walk_time_minutes = 4;
    settings.brightness = DisplayBrightness::HIGH;
    settings.flip_direction_arrows = false;
    return settings;
}

static DeviceSettings makeSetupModeSettings() {
    DeviceSettings settings = makeValidSettings();
    strcpy(settings.wifi.ssid, "Saved WiFi");
    strcpy(settings.wifi.password, "SavedPass");
    settings.site.site_id = 9192;
    settings.site.transport_filter = TransportMode::TRAIN;
    settings.startup_direction = 2;
    settings.walk_time_minutes = 6;
    settings.brightness = DisplayBrightness::LOW;
    settings.flip_direction_arrows = true;
    settings.setup.needs_setup = true;
    return settings;
}

static Queues makeQueues() {
    Queues queues {};
    queues.system_in_queue = xQueueCreate(kSystemQueueLength, sizeof(SystemEvent));
    queues.network_in_queue = xQueueCreate(kNetworkQueueLength, sizeof(NetworkCommand));
    queues.network_state_box = xQueueCreate(1, sizeof(NetworkState));
    queues.mode_request_box = xQueueCreate(1, sizeof(ModeRequest));
    return queues;
}

// As the network task does: the state goes in the mailbox, stamped with the
// mode request it answers, and SystemManager reads it at its next turn.
static void sendNetworkState(const NetworkState& network_state) {
    NetworkState stamped = network_state;
    stamped.mode_id = SystemManagerHostTestAccess::modeId(*system_manager);
    xQueueOverwrite(test_queues.network_state_box, &stamped);
    SystemManagerHostTestAccess::readNetworkState(*system_manager);
}

// The mode SystemManager last asked for, if it asked since the last look.
static bool takeModeRequest(ModeRequest* request) {
    return xQueueReceive(test_queues.mode_request_box, request, 0) == pdTRUE;
}

static void assertModeRequested(NetworkMode mode) {
    ModeRequest request {};
    TEST_ASSERT_TRUE(takeModeRequest(&request));
    TEST_ASSERT_EQUAL(mode, request.mode);
}

static void assertNoModeRequested() {
    ModeRequest request {};
    TEST_ASSERT_FALSE(takeModeRequest(&request));
}

// SL's clock in the tests: 2026-12-24 23:09:31 UTC.
static constexpr uint32_t kSlTime = 1798153771u;

// A good reply, arriving now: trains in direction 1, this many seconds away.
static NetworkState makeReply(std::initializer_list<int32_t> seconds_away) {
    static uint8_t replies = 0;
    NetworkState network_state {};
    network_state.link_up = true;
    network_state.has_fetched = true;
    network_state.consecutive_ok = ++replies;
    network_state.last_fetch_ok_tick = fake_tick;
    network_state.sl_time_s = kSlTime + fake_tick / configTICK_RATE_HZ;
    DirectionDepartures& direction = network_state.departures.directions[0];
    for (int32_t away : seconds_away) {
        Departure& departure = direction.departures[direction.count];
        departure.direction_code = 1;
        departure.id = 19;
        departure.journey_id = 1000 + direction.count;
        departure.expected_s = network_state.sl_time_s + away;
        direction.count++;
    }
    return network_state;
}

static void sendSystemEvent(SystemEventType type) {
    SystemEvent system_event {};
    system_event.type = type;
    SystemManagerHostTestAccess::handleEvent(*system_manager, system_event);
}

static DisplayState currentDisplayState() {
    SystemManagerHostTestAccess::updateScreen(*system_manager);
    return SystemManagerHostTestAccess::buildDisplayState(*system_manager);
}

static void advanceMs(uint32_t ms) {
    fake_tick += pdMS_TO_TICKS(ms);
}

static void drainNetworkQueue() {
    NetworkCommand command {};
    while (xQueueReceive(test_queues.network_in_queue, &command, 0) == pdTRUE) {
    }
    ModeRequest request {};
    takeModeRequest(&request);
}

static void restartSystemManager() {
    delete system_manager;
    system_manager = new SystemManager(&test_queues, &test_display);
    system_manager->init();
}

static void deleteQueues(Queues* queues) {
    if (queues == nullptr) {
        return;
    }

    if (queues->system_in_queue != nullptr) {
        vQueueDelete(queues->system_in_queue);
        queues->system_in_queue = nullptr;
    }

    if (queues->network_in_queue != nullptr) {
        vQueueDelete(queues->network_in_queue);
        queues->network_in_queue = nullptr;
    }
    vQueueDelete(queues->network_state_box);
    queues->network_state_box = nullptr;
    vQueueDelete(queues->mode_request_box);
    queues->mode_request_box = nullptr;
}

void setUp(void)
{
    loaded_settings_stub = makeValidSettings();
    test_queues = makeQueues();
    last_display_state = DisplayState {};
    last_animation = DisplayAnimation::NONE;
    ripple_count = 0;
    fake_tick = 0;
    saved_setup_failure = 0;
    save_settings_result = true;
    g_stub_boot_count = 0;
    test_display = Display {};
    system_manager = new SystemManager(&test_queues, &test_display);
    system_manager->init();
}

void tearDown(void)
{
    delete system_manager;
    system_manager = nullptr;
    deleteQueues(&test_queues);
}

QueueHandle_t xQueueCreate(UBaseType_t queue_length, UBaseType_t item_size) {
    HostQueue* queue = new HostQueue;
    queue->item_size = item_size;
    queue->queue_length = queue_length;
    return queue;
}

BaseType_t xQueueSend(QueueHandle_t queue, const void* item, TickType_t ticks_to_wait) {
    (void)ticks_to_wait;

    if (queue == nullptr || item == nullptr) {
        return pdFALSE;
    }

    if (queue->count >= queue->queue_length ||
        queue->count >= (sizeof(queue->items) / sizeof(queue->items[0])) ||
        queue->item_size > sizeof(queue->items[0])) {
        return pdFALSE;
    }

    memcpy(queue->items[queue->count], item, queue->item_size);
    queue->count++;
    return pdTRUE;
}

BaseType_t xQueueOverwrite(QueueHandle_t queue, const void* item) {
    if (queue == nullptr || item == nullptr || queue->queue_length != 1) {
        return pdFALSE;
    }
    memcpy(queue->items[0], item, queue->item_size);
    queue->count = 1;
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t queue, void* buffer, TickType_t ticks_to_wait) {
    (void)ticks_to_wait;

    if (queue == nullptr || buffer == nullptr || queue->count == 0) {
        return pdFALSE;
    }

    memcpy(buffer, queue->items[0], queue->item_size);

    for (UBaseType_t i = 1; i < queue->count; i++) {
        memcpy(queue->items[i - 1], queue->items[i], queue->item_size);
    }

    queue->count--;
    return pdTRUE;
}

void vQueueDelete(QueueHandle_t queue) {
    delete queue;
}

BaseType_t xTaskCreatePinnedToCore(
    TaskFunction_t task_code,
    const char* name,
    uint32_t stack_depth,
    void* parameters,
    UBaseType_t priority,
    TaskHandle_t* task_handle,
    BaseType_t core_id
) {
    static int task_handle_stub = 0;

    (void)task_code;
    (void)name;
    (void)stack_depth;
    (void)parameters;
    (void)priority;
    (void)core_id;

    if (task_handle != nullptr) {
        *task_handle = &task_handle_stub;
    }

    return pdPASS;
}

TickType_t xTaskGetTickCount(void) {
    return fake_tick;
}

void vTaskDelayUntil(TickType_t* previous_wake_time, TickType_t time_increment) {
    (void)previous_wake_time;
    (void)time_increment;
}

extern "C" void button_service_init() {
}

extern "C" void button_init(const button_cfg_t* cfg, button_t* button_handle) {
    if (cfg == nullptr || button_handle == nullptr) {
        return;
    }

    button_handle->gpio_num = cfg->gpio_num;
    button_handle->pressed_level = false;
    button_handle->current_edge = false;
    button_handle->short_press_max = cfg->short_press_max;
    button_handle->long_press_dur = cfg->long_press_dur;
    button_handle->btn_callback = cfg->btn_callback;
    button_handle->user_data = cfg->user_data;
    button_handle->timer = nullptr;
    button_handle->press_time = 0;
}

bool loadDeviceSettings(DeviceSettings* settings) {
    if (settings == nullptr) {
        return false;
    }

    *settings = loaded_settings_stub;
    return true;
}

bool loadStateValue(const char* key, uint32_t* value) {
    if (strcmp(key, kStateKeySetupFailure) != 0) {
        return false;
    }
    *value = saved_setup_failure;
    return true;
}

bool saveStateValue(const char* key, uint32_t value) {
    if (strcmp(key, kStateKeySetupFailure) == 0) {
        saved_setup_failure = value;
    }
    return true;
}

bool saveDeviceSettings(const DeviceSettings& settings) {
    (void)settings;
    return save_settings_result;
}

void Display::init() {
}

void Display::setState(const DisplayState& display_state) {
    last_display_state = display_state;
}

void Display::playAnimation(DisplayAnimation animation) {
    last_animation = animation;
}

void Display::playRipple() {
    ripple_count++;
}

void Display::update(uint32_t now_ms) {
    (void)now_ms;
}

void test_system_manager_start_runtime_queues_start_normal_mode_when_loaded_settings_are_valid(void)
{
    TEST_ASSERT_NOT_NULL(test_queues.system_in_queue);
    TEST_ASSERT_NOT_NULL(test_queues.network_in_queue);
    TEST_ASSERT_NOT_NULL(system_manager);

    SystemManagerHostTestAccess::startRuntime(*system_manager);

    // The request is in the mailbox, and a command wakes the network task.
    ModeRequest command {};
    TEST_ASSERT_TRUE(takeModeRequest(&command));
    TEST_ASSERT_EQUAL(NetworkMode::NORMAL, command.mode);
    TEST_ASSERT_EQUAL_UINT32(1, command.id);
    NetworkCommand wake {};
    TEST_ASSERT_EQUAL(pdTRUE, xQueueReceive(test_queues.network_in_queue, &wake, 0));
    TEST_ASSERT_EQUAL(NetworkCommandType::MODE_REQUEST, wake.type);
    TEST_ASSERT_EQUAL_UINT32(loaded_settings_stub.site.site_id, command.settings.site.site_id);
    TEST_ASSERT_EQUAL_UINT8(loaded_settings_stub.startup_direction, command.settings.startup_direction);
    TEST_ASSERT_EQUAL_UINT8(loaded_settings_stub.walk_time_minutes, command.settings.walk_time_minutes);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(loaded_settings_stub.brightness),
        static_cast<int>(command.settings.brightness)
    );
    TEST_ASSERT_EQUAL(loaded_settings_stub.flip_direction_arrows, command.settings.flip_direction_arrows);
    TEST_ASSERT_EQUAL_CHAR(loaded_settings_stub.wifi.ssid[0], command.settings.wifi.ssid[0]);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(DisplayAnimation::BOOT),
        static_cast<int>(last_animation)
    );
}

void test_system_manager_start_runtime_queues_start_setup_mode_with_loaded_settings(void)
{
    loaded_settings_stub = makeSetupModeSettings();
    delete system_manager;
    system_manager = new SystemManager(&test_queues, &test_display);
    system_manager->init();

    SystemManagerHostTestAccess::startRuntime(*system_manager);

    ModeRequest command {};
    TEST_ASSERT_TRUE(takeModeRequest(&command));
    TEST_ASSERT_EQUAL(NetworkMode::SETUP, command.mode);
    TEST_ASSERT_EQUAL_UINT32(loaded_settings_stub.site.site_id, command.settings.site.site_id);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(loaded_settings_stub.site.transport_filter),
        static_cast<int>(command.settings.site.transport_filter)
    );
    TEST_ASSERT_EQUAL_UINT8(loaded_settings_stub.startup_direction, command.settings.startup_direction);
    TEST_ASSERT_EQUAL_UINT8(loaded_settings_stub.walk_time_minutes, command.settings.walk_time_minutes);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(loaded_settings_stub.brightness),
        static_cast<int>(command.settings.brightness)
    );
    TEST_ASSERT_EQUAL(loaded_settings_stub.flip_direction_arrows, command.settings.flip_direction_arrows);
    TEST_ASSERT_EQUAL_STRING(loaded_settings_stub.wifi.ssid, command.settings.wifi.ssid);
    TEST_ASSERT_EQUAL_STRING(loaded_settings_stub.wifi.password, command.settings.wifi.password);
}

void test_system_manager_enters_connecting_state_when_network_reports_connecting(void)
{
    NetworkState network_state {};
    network_state.link_up = false;

    sendNetworkState(network_state);

    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(SystemState::CONNECTING),
        static_cast<int>(display_state.system_state)
    );
}

void test_system_manager_enters_connected_state_when_network_is_ready_with_no_departures(void)
{
    NetworkState network_state {};
    network_state.link_up = true;

    sendNetworkState(network_state);

    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(SystemState::CONNECTED),
        static_cast<int>(display_state.system_state)
    );
}

void test_system_manager_shows_question_then_cross_as_data_gets_old(void)
{
    NetworkState network_state {};
    network_state.link_up = true;
    network_state.has_fetched = true;
    network_state.last_fetch_ok_tick = fake_tick;
    network_state.problem_code = 31;
    network_state.departures.directions[0].count = 1;
    sendNetworkState(network_state);
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, currentDisplayState().system_state);

    advanceMs(60 * 1000 - 100);
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, currentDisplayState().system_state);
    advanceMs(100);
    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(SystemState::PROBLEM, display_state.system_state);
    TEST_ASSERT_EQUAL(ProblemSymbol::QUESTION, display_state.problem_symbol);
    TEST_ASSERT_EQUAL(ProblemWord::SL, display_state.problem_word);
    TEST_ASSERT_EQUAL_UINT8(31, display_state.problem_code);

    advanceMs(10 * 60 * 1000);
    TEST_ASSERT_EQUAL(ProblemSymbol::CROSS, currentDisplayState().problem_symbol);
}

void test_system_manager_short_press_on_a_problem_shows_the_code(void)
{
    NetworkState network_state {};
    network_state.problem_code = 41;
    sendNetworkState(network_state);
    TEST_ASSERT_EQUAL(ProblemSymbol::BANG, currentDisplayState().problem_symbol);

    sendSystemEvent(SystemEventType::SHORT_PRESS);
    TEST_ASSERT_EQUAL(DisplayAnimation::SHOW_CODE, last_animation);
}

void test_system_manager_short_press_in_setup_cancels_when_settings_exist(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    drainNetworkQueue();

    sendSystemEvent(SystemEventType::SHORT_PRESS);
    assertModeRequested(NetworkMode::NORMAL);
    TEST_ASSERT_EQUAL(SystemState::CONNECTING, currentDisplayState().system_state);
}

void test_system_manager_short_press_in_setup_without_settings_does_nothing(void)
{
    loaded_settings_stub = makeSetupModeSettings();
    restartSystemManager();
    SystemManagerHostTestAccess::startRuntime(*system_manager);
    drainNetworkQueue();

    sendSystemEvent(SystemEventType::SHORT_PRESS);
    assertNoModeRequested();
    TEST_ASSERT_EQUAL(SystemState::SETUP, currentDisplayState().system_state);
}

void test_system_manager_repeated_crashes_show_bang_until_setup_opens(void)
{
    for (size_t i = 0; i < 3; i++) {
        g_stub_boots[i].reset_reason = 4;   // panic
        g_stub_boots[i].prev_uptime_s = 60;
    }
    g_stub_boot_count = 3;
    restartSystemManager();
    SystemManagerHostTestAccess::startRuntime(*system_manager);

    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(ProblemSymbol::BANG, display_state.problem_symbol);
    TEST_ASSERT_EQUAL_UINT8(53, display_state.problem_code);

    sendSystemEvent(SystemEventType::FORCE_SETUP);
    TEST_ASSERT_EQUAL(SystemState::SETUP, currentDisplayState().system_state);
}

// The setup page explains the restarts for an hour, also after setup opened.
void test_system_manager_repeated_crashes_are_explained_for_an_hour(void)
{
    for (size_t i = 0; i < 3; i++) {
        g_stub_boots[i].reset_reason = 4;   // panic
        g_stub_boots[i].prev_uptime_s = 60;
    }
    g_stub_boot_count = 3;
    restartSystemManager();
    SystemManagerHostTestAccess::startRuntime(*system_manager);
    TEST_ASSERT_EQUAL_UINT32(53, saved_setup_failure);

    sendSystemEvent(SystemEventType::FORCE_SETUP);
    advanceMs(59 * 60 * 1000);
    currentDisplayState();
    TEST_ASSERT_EQUAL_UINT32(53, saved_setup_failure);

    advanceMs(60 * 1000);
    currentDisplayState();
    TEST_ASSERT_EQUAL_UINT32(0, saved_setup_failure);
}

// A start without repeated restarts forgets an old 53, but not a Wi-Fi or
// stop failure: that one goes when departures arrive.
void test_system_manager_start_forgets_only_old_restarts(void)
{
    saved_setup_failure = 53;
    restartSystemManager();
    TEST_ASSERT_EQUAL_UINT32(0, saved_setup_failure);

    saved_setup_failure = 41;
    restartSystemManager();
    TEST_ASSERT_EQUAL_UINT32(41, saved_setup_failure);
}

void test_system_manager_setup_times_out_without_page_activity(void)
{
    SystemManagerHostTestAccess::startRuntime(*system_manager);
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    NetworkState network_state {};
    network_state.mode = NetworkMode::SETUP;
    sendNetworkState(network_state);
    drainNetworkQueue();

    // Activity after 9 min: the 10 min start again.
    advanceMs(9 * 60 * 1000);
    sendSystemEvent(SystemEventType::SETUP_PROGRESS);
    advanceMs(9 * 60 * 1000);
    SystemManagerHostTestAccess::checkSetupTimeout(*system_manager);
    assertNoModeRequested();

    advanceMs(60 * 1000);
    SystemManagerHostTestAccess::checkSetupTimeout(*system_manager);
    assertModeRequested(NetworkMode::NORMAL);

    // The network side answers: the spinner, not a problem.
    network_state = NetworkState {};
    network_state.mode = NetworkMode::NORMAL;
    sendNetworkState(network_state);
    TEST_ASSERT_EQUAL(SystemState::CONNECTING, currentDisplayState().system_state);
}

void test_system_manager_failed_save_shows_cross_52(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    save_settings_result = false;

    SystemEvent system_event {};
    system_event.type = SystemEventType::SETUP_CONFIG;
    strcpy(system_event.setup_config.wifi.ssid, "Home");
    strcpy(system_event.setup_config.wifi.password, "password1");
    system_event.setup_config.site.site_id = 9192;
    system_event.setup_config.startup_direction = 1;
    SystemManagerHostTestAccess::handleEvent(*system_manager, system_event);

    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(SystemState::PROBLEM, display_state.system_state);
    TEST_ASSERT_EQUAL(ProblemSymbol::CROSS, display_state.problem_symbol);
    TEST_ASSERT_EQUAL_UINT8(52, display_state.problem_code);
}

void test_system_manager_hold_fill_grows_from_half_a_second(void)
{
    sendSystemEvent(SystemEventType::BUTTON_DOWN);
    advanceMs(400);
    TEST_ASSERT_EQUAL_UINT8(0, currentDisplayState().hold_rows);
    advanceMs(100);
    TEST_ASSERT_EQUAL_UINT8(1, currentDisplayState().hold_rows);
    advanceMs(2500);
    TEST_ASSERT_EQUAL_UINT8(8, currentDisplayState().hold_rows);

    sendSystemEvent(SystemEventType::BUTTON_CANCEL);
    TEST_ASSERT_EQUAL_UINT8(0, currentDisplayState().hold_rows);
}

// The tests' SL clock starts at 23:09 UTC on 24 December; the sun comes up
// in Stockholm at 07:45 UTC and goes down at 13:51.
void test_system_manager_night_look_while_the_sun_is_down(void)
{
    // No reply yet, so no clock: the normal look.
    TEST_ASSERT_FALSE(currentDisplayState().night);

    sendNetworkState(makeReply({ 200 }));
    TEST_ASSERT_TRUE(currentDisplayState().night);

    // The night goes by on the device's own count from SL's clock.
    advanceMs((8 * 60 + 25) * 60 * 1000);       // 07:34
    TEST_ASSERT_TRUE(currentDisplayState().night);
    advanceMs(20 * 60 * 1000);                  // 07:54
    TEST_ASSERT_FALSE(currentDisplayState().night);

    advanceMs(6 * 60 * 60 * 1000);              // 13:54
    TEST_ASSERT_TRUE(currentDisplayState().night);

    // Setup has the normal look: the code has to be read. Also when the
    // network's answer still carries a clock.
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    TEST_ASSERT_FALSE(currentDisplayState().night);
    NetworkState setup_state = makeReply({});
    setup_state.mode = NetworkMode::SETUP;
    sendNetworkState(setup_state);
    TEST_ASSERT_FALSE(currentDisplayState().night);
}

void test_system_manager_no_night_look_when_night_mode_is_off(void)
{
    loaded_settings_stub = makeValidSettings();
    loaded_settings_stub.night_mode = false;
    restartSystemManager();

    sendNetworkState(makeReply({ 200 }));
    TEST_ASSERT_FALSE(currentDisplayState().night);
}

void test_system_manager_every_press_down_starts_a_ripple(void)
{
    TEST_ASSERT_EQUAL_UINT32(0, ripple_count);

    sendSystemEvent(SystemEventType::BUTTON_DOWN);
    TEST_ASSERT_EQUAL_UINT32(1, ripple_count);

    // Letting go adds nothing.
    sendSystemEvent(SystemEventType::SHORT_PRESS);
    TEST_ASSERT_EQUAL_UINT32(1, ripple_count);

    // Also in setup, where a press may do nothing else.
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    sendSystemEvent(SystemEventType::BUTTON_DOWN);
    sendSystemEvent(SystemEventType::BUTTON_CANCEL);
    TEST_ASSERT_EQUAL_UINT32(2, ripple_count);
}

void test_system_manager_mode_request_gets_through_a_full_command_queue(void)
{
    NetworkCommand filler {};
    while (xQueueSend(test_queues.network_in_queue, &filler, 0) == pdTRUE) {
    }
    SystemManagerHostTestAccess::startRuntime(*system_manager);
    assertModeRequested(NetworkMode::NORMAL);

    // Only the latest request counts.
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    sendSystemEvent(SystemEventType::SHORT_PRESS);
    ModeRequest request {};
    TEST_ASSERT_TRUE(takeModeRequest(&request));
    TEST_ASSERT_EQUAL(NetworkMode::NORMAL, request.mode);
    TEST_ASSERT_EQUAL_UINT32(3, request.id);
    assertNoModeRequested();
}

void test_system_manager_drops_a_network_state_from_before_the_mode_request(void)
{
    SystemManagerHostTestAccess::startRuntime(*system_manager);

    // The network task was still in normal mode when setup was asked for:
    // its state from before must not bring the departures back.
    NetworkState old_state {};
    old_state.mode_id = SystemManagerHostTestAccess::modeId(*system_manager);
    old_state.link_up = true;
    old_state.has_fetched = true;
    old_state.departures.directions[0].count = 1;

    sendSystemEvent(SystemEventType::FORCE_SETUP);
    xQueueOverwrite(test_queues.network_state_box, &old_state);
    SystemManagerHostTestAccess::readNetworkState(*system_manager);
    TEST_ASSERT_EQUAL(SystemState::SETUP, currentDisplayState().system_state);

    // The answer to the request is taken, and the mailbox keeps only the latest.
    NetworkState first {};
    first.mode = NetworkMode::SETUP;
    first.mode_id = SystemManagerHostTestAccess::modeId(*system_manager);
    NetworkState latest = first;
    strcpy(latest.setup_code, "76543210");
    xQueueOverwrite(test_queues.network_state_box, &first);
    xQueueOverwrite(test_queues.network_state_box, &latest);
    SystemManagerHostTestAccess::readNetworkState(*system_manager);
    TEST_ASSERT_EQUAL_STRING("76543210", currentDisplayState().setup_code);
}

void test_system_manager_enters_no_departures_state_when_network_is_ready_with_empty_departures(void)
{
    NetworkState network_state {};
    network_state.link_up = true;
    network_state.has_fetched = true;

    sendNetworkState(network_state);

    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(SystemState::NO_DEPARTURES),
        static_cast<int>(display_state.system_state)
    );
}

void test_system_manager_enters_departures_state_when_network_has_departures(void)
{
    NetworkState network_state {};
    network_state.link_up = true;
    network_state.has_fetched = true;
    network_state.last_fetch_ok_tick = fake_tick;
    network_state.sl_time_s = kSlTime;
    network_state.departures.directions[0].count = 1;
    network_state.departures.directions[0].departures[0].expected_s = kSlTime + 5 * 60 + 30;

    sendNetworkState(network_state);

    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(SystemState::DEPARTURES),
        static_cast<int>(display_state.system_state)
    );
    TEST_ASSERT_EQUAL_STRING("5 min", display_state.departure_text);
    TEST_ASSERT_EQUAL_UINT8(loaded_settings_stub.walk_time_minutes, display_state.walk_time_minutes);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(loaded_settings_stub.brightness),
        static_cast<int>(display_state.brightness)
    );
}

void test_system_manager_uses_default_arrow_mapping_when_flip_setting_is_off(void)
{
    SystemEvent system_event {};
    system_event.type = SystemEventType::SHORT_PRESS;

    SystemManagerHostTestAccess::handleEvent(*system_manager, system_event);

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(DisplayAnimation::DIRECTION_RIGHT),
        static_cast<int>(last_animation)
    );
}

void test_system_manager_flips_arrow_mapping_when_setting_is_on(void)
{
    loaded_settings_stub = makeValidSettings();
    loaded_settings_stub.flip_direction_arrows = true;
    delete system_manager;
    system_manager = new SystemManager(&test_queues, &test_display);
    system_manager->init();

    SystemEvent system_event {};
    system_event.type = SystemEventType::SHORT_PRESS;

    SystemManagerHostTestAccess::handleEvent(*system_manager, system_event);

    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(DisplayAnimation::DIRECTION_LEFT),
        static_cast<int>(last_animation)
    );
}

void test_system_manager_setup_times_out_after_10_min_only_with_settings(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    drainNetworkQueue();

    advanceMs(10 * 60 * 1000 - 100);
    SystemManagerHostTestAccess::checkSetupTimeout(*system_manager);
    assertNoModeRequested();

    advanceMs(100);
    SystemManagerHostTestAccess::checkSetupTimeout(*system_manager);
    assertModeRequested(NetworkMode::NORMAL);
}

void test_system_manager_setup_without_settings_never_times_out(void)
{
    loaded_settings_stub = makeSetupModeSettings();
    restartSystemManager();
    SystemManagerHostTestAccess::startRuntime(*system_manager);
    drainNetworkQueue();

    advanceMs(24 * 60 * 60 * 1000);
    SystemManagerHostTestAccess::checkSetupTimeout(*system_manager);
    assertNoModeRequested();
    TEST_ASSERT_EQUAL(SystemState::SETUP, currentDisplayState().system_state);
}

// The setup network is up: the state carries its code.
static void sendSetupCode(const char* code) {
    NetworkState network_state {};
    network_state.mode = NetworkMode::SETUP;
    strcpy(network_state.setup_code, code);
    sendNetworkState(network_state);
}

void test_system_manager_shows_the_setup_code_only_in_setup(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    sendSetupCode("01234567");
    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(SystemState::SETUP, display_state.system_state);
    TEST_ASSERT_EQUAL_STRING("01234567", display_state.setup_code);

    // Leaving setup forgets it.
    sendSystemEvent(SystemEventType::SHORT_PRESS);
    TEST_ASSERT_EQUAL_STRING("", currentDisplayState().setup_code);
}

void test_system_manager_lockout_with_settings_goes_back_to_departures(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    sendSetupCode("01234567");
    drainNetworkQueue();

    NetworkState network_state {};
    network_state.mode = NetworkMode::SETUP_LOCKED;
    sendNetworkState(network_state);

    TEST_ASSERT_EQUAL(DisplayAnimation::LOCKOUT, last_animation);
    assertModeRequested(NetworkMode::NORMAL);
    TEST_ASSERT_EQUAL(SystemState::CONNECTING, currentDisplayState().system_state);
}

void test_system_manager_lockout_without_settings_shows_bang_until_pressed(void)
{
    loaded_settings_stub = makeSetupModeSettings();
    restartSystemManager();
    SystemManagerHostTestAccess::startRuntime(*system_manager);
    drainNetworkQueue();

    NetworkState network_state {};
    network_state.mode = NetworkMode::SETUP_LOCKED;
    sendNetworkState(network_state);

    assertNoModeRequested();
    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(ProblemSymbol::BANG, display_state.problem_symbol);

    sendSystemEvent(SystemEventType::FORCE_SETUP);
    assertModeRequested(NetworkMode::SETUP);
}

static SystemEvent makeSaveEvent(uint32_t request_id) {
    SystemEvent system_event {};
    system_event.type = SystemEventType::SETUP_CONFIG;
    system_event.request_id = request_id;
    strcpy(system_event.setup_config.wifi.ssid, "Home");
    strcpy(system_event.setup_config.wifi.password, "password1");
    system_event.setup_config.site.site_id = 9192;
    system_event.setup_config.startup_direction = 1;
    return system_event;
}

void test_system_manager_save_answers_the_page_then_leaves_setup(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    drainNetworkQueue();

    SystemManagerHostTestAccess::handleEvent(*system_manager, makeSaveEvent(7));
    NetworkCommand command {};
    TEST_ASSERT_EQUAL(pdTRUE, xQueueReceive(test_queues.network_in_queue, &command, 0));
    TEST_ASSERT_EQUAL(NetworkCommandType::SAVE_RESULT, command.type);
    TEST_ASSERT_EQUAL_UINT32(7, command.request_id);
    TEST_ASSERT_TRUE(command.ok);

    // Setup stays open a moment so the page can show "saved".
    assertNoModeRequested();
    advanceMs(1900);
    SystemManagerHostTestAccess::checkLeaveSetup(*system_manager);
    assertNoModeRequested();
    advanceMs(100);
    SystemManagerHostTestAccess::checkLeaveSetup(*system_manager);
    assertModeRequested(NetworkMode::NORMAL);
}

void test_system_manager_failed_save_is_reported_to_the_page(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    drainNetworkQueue();
    save_settings_result = false;

    SystemManagerHostTestAccess::handleEvent(*system_manager, makeSaveEvent(8));
    NetworkCommand command {};
    TEST_ASSERT_EQUAL(pdTRUE, xQueueReceive(test_queues.network_in_queue, &command, 0));
    TEST_ASSERT_EQUAL(NetworkCommandType::SAVE_RESULT, command.type);
    TEST_ASSERT_FALSE(command.ok);
    advanceMs(5000);
    SystemManagerHostTestAccess::checkLeaveSetup(*system_manager);
    assertNoModeRequested();
}

void test_system_manager_display_preview_rolls_back_unless_saved(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    SystemEvent preview {};
    preview.type = SystemEventType::PREVIEW_DISPLAY;
    preview.preview_brightness = DisplayBrightness::LOW;
    preview.preview_rotate_180 = true;
    SystemManagerHostTestAccess::handleEvent(*system_manager, preview);

    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(DisplayBrightness::LOW, display_state.brightness);
    TEST_ASSERT_TRUE(display_state.rotate_display_180);

    // Cancel: back to the saved values.
    sendSystemEvent(SystemEventType::SHORT_PRESS);
    display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(DisplayBrightness::HIGH, display_state.brightness);
    TEST_ASSERT_FALSE(display_state.rotate_display_180);
}

void test_system_manager_holding_the_button_in_setup_keeps_the_code(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    sendSetupCode("01234567");
    drainNetworkQueue();

    sendSystemEvent(SystemEventType::FORCE_SETUP);
    assertNoModeRequested();
    TEST_ASSERT_EQUAL_STRING("01234567", currentDisplayState().setup_code);
}

void test_system_manager_failed_save_clears_when_setup_is_cancelled(void)
{
    sendSystemEvent(SystemEventType::FORCE_SETUP);
    drainNetworkQueue();
    save_settings_result = false;
    SystemManagerHostTestAccess::handleEvent(*system_manager, makeSaveEvent(9));
    drainNetworkQueue();
    TEST_ASSERT_EQUAL_UINT8(52, currentDisplayState().problem_code);

    // A short press still cancels setup, and `x` 52 goes with it.
    sendSystemEvent(SystemEventType::SHORT_PRESS);
    assertModeRequested(NetworkMode::NORMAL);
    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(SystemState::CONNECTING, display_state.system_state);
    TEST_ASSERT_EQUAL_UINT8(0, display_state.problem_code);
}

void test_system_manager_counts_the_minutes_down_by_itself(void)
{
    sendNetworkState(makeReply({ 200, 600 }));
    TEST_ASSERT_EQUAL_STRING("3 min", currentDisplayState().departure_text);
    advanceMs(20 * 1000);
    TEST_ASSERT_EQUAL_STRING("3 min", currentDisplayState().departure_text);
    advanceMs(1000);
    TEST_ASSERT_EQUAL_STRING("2 min", currentDisplayState().departure_text);

    // No new reply (the fetch is refused): the number goes on by itself.
    advanceMs(30 * 1000);
    TEST_ASSERT_EQUAL_STRING("2 min", currentDisplayState().departure_text);
    advanceMs(8 * 1000);
    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, display_state.system_state);
    TEST_ASSERT_EQUAL_STRING("2 min", display_state.departure_text);

    // 60 s without a good reply: `?`, no number.
    advanceMs(1000);
    TEST_ASSERT_EQUAL(SystemState::PROBLEM, currentDisplayState().system_state);
}

void test_system_manager_nu_then_the_next_train_when_the_fetch_fails(void)
{
    sendNetworkState(makeReply({ 10, 400 }));
    TEST_ASSERT_EQUAL_STRING("Nu", currentDisplayState().departure_text);
    advanceMs(39 * 1000);
    TEST_ASSERT_EQUAL_STRING("Nu", currentDisplayState().departure_text);
    // 30 s after its time and no new reply: the next train.
    advanceMs(1000);
    TEST_ASSERT_EQUAL_STRING("6 min", currentDisplayState().departure_text);
}

void test_system_manager_nu_stays_while_sl_lists_the_train(void)
{
    // A reply every 20 s, each still listing the train that should have left.
    for (int reply = 0; reply < 7; reply++) {
        int32_t first = 10 - 20 * reply;
        sendNetworkState(makeReply({ first, first + 390 }));
        advanceMs(19 * 1000);
        TEST_ASSERT_EQUAL_STRING("Nu", currentDisplayState().departure_text);
        advanceMs(1000);
    }
    // SL removes it: the next one shows.
    sendNetworkState(makeReply({ 250 }));
    TEST_ASSERT_EQUAL_STRING("4 min", currentDisplayState().departure_text);
}

void test_system_manager_number_does_not_step_up_for_a_small_delay(void)
{
    sendNetworkState(makeReply({ 185 }));
    TEST_ASSERT_EQUAL_STRING("3 min", currentDisplayState().departure_text);

    // 20 s later SL's time for the same train is 15 s later: it would read
    // "3 min" again after the device had gone to "2 min".
    advanceMs(20 * 1000);
    TEST_ASSERT_EQUAL_STRING("2 min", currentDisplayState().departure_text);
    sendNetworkState(makeReply({ 180 }));
    TEST_ASSERT_EQUAL_STRING("2 min", currentDisplayState().departure_text);

    // Held up by a minute: follow SL.
    advanceMs(20 * 1000);
    sendNetworkState(makeReply({ 205 }));
    TEST_ASSERT_EQUAL_STRING("3 min", currentDisplayState().departure_text);
}

// The only train, 25 min away, is cancelled: SL's list is empty from then on.
void test_system_manager_cancelled_last_train_gives_z_after_a_minute(void)
{
    SystemManagerHostTestAccess::startRuntime(*system_manager);
    NetworkState network_state = makeReply({ 25 * 60 + 30 });
    sendNetworkState(network_state);

    // The network side counts the empty replies 20, 25, 35 and 55 s later.
    network_state.consecutive_ok = 0;
    network_state.problem_code = 33;
    const uint32_t waits_ms[] = { 20000, 5000, 10000, 20000 };
    for (uint32_t wait_ms : waits_ms) {
        advanceMs(wait_ms);
        network_state.empty_replies++;
        network_state.last_empty_tick = fake_tick;
        sendNetworkState(network_state);
        TEST_ASSERT_EQUAL(SystemState::DEPARTURES, currentDisplayState().system_state);
    }
    TEST_ASSERT_EQUAL_STRING("24 min", currentDisplayState().departure_text);

    advanceMs(4980);
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, currentDisplayState().system_state);
    advanceMs(20);
    TEST_ASSERT_EQUAL(SystemState::NO_DEPARTURES, currentDisplayState().system_state);

    // Trains again: the number is back at once.
    advanceMs(20000);
    sendNetworkState(makeReply({ 5 * 60 + 30 }));
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, currentDisplayState().system_state);
    TEST_ASSERT_EQUAL_STRING("5 min", currentDisplayState().departure_text);
}

void test_system_manager_empty_direction_shows_z_only_from_a_reply(void)
{
    // One train, then the fetch fails: it stays "Nu", it never turns into Z z.
    sendNetworkState(makeReply({ 5 }));
    advanceMs(50 * 1000);
    DisplayState display_state = currentDisplayState();
    TEST_ASSERT_EQUAL(SystemState::DEPARTURES, display_state.system_state);
    TEST_ASSERT_EQUAL_STRING("Nu", display_state.departure_text);

    // A good reply without a train in this direction: Z z.
    sendNetworkState(makeReply({}));
    TEST_ASSERT_EQUAL(SystemState::NO_DEPARTURES, currentDisplayState().system_state);
}
