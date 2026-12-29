// Test program: do tasks run in parallel on the two cores of the ESP32-S3?
//
// It uses no camera and no WiFi. It repeats all tests every 10 s, so a reader
// that connects late still gets a full run. Each run starts with a BEGIN line
// and ends with a RESULT line. scripts/cam-dev.sh reads these lines.
//
// Tests 2, 3b and 5a are controls. They show that the measurement gives a
// different answer when the condition is not true.

#include <Arduino.h>

constexpr UBaseType_t PRIO_LOW = 2;
constexpr UBaseType_t PRIO_WORK = 3;
constexpr UBaseType_t PRIO_HIGH = 4;
constexpr UBaseType_t PRIO_COORDINATOR = 10;  // must start all tasks at once
constexpr uint32_t STACK_BYTES = 4096;

// Keep each block of work on core 0 below 5 s. The watchdog monitors the idle
// task of core 0 and restarts the chip after that time.
constexpr uint32_t WORK_ITERATIONS = 10000000;
constexpr size_t PSRAM_WORDS = 256 * 1024;  // 1 MB, larger than the cache
constexpr int PSRAM_PASSES = 4;

static int failures = 0;

static void report(const char *name, bool passed) {
  Serial.printf("  [%s] %s\n", passed ? " ok " : "FAIL", name);
  if (!passed) failures++;
}

// A task that waits for the start signal, runs one function and records the
// time and the core.
struct Job {
  void (*run)(Job &);
  int core;
  UBaseType_t priority;
  uint32_t repeat;
  const uint32_t *memory;
  uint32_t result;
  int coreSeen;
  uint32_t startUs;
  uint32_t endUs;
  TaskHandle_t handle;
  SemaphoreHandle_t done;
};

static Job makeJob(void (*run)(Job &), int core, UBaseType_t priority,
                   uint32_t repeat = 1, const uint32_t *memory = nullptr) {
  Job job = {};
  job.run = run;
  job.core = core;
  job.priority = priority;
  job.repeat = repeat;
  job.memory = memory;
  return job;
}

static void jobTask(void *arg) {
  Job &job = *static_cast<Job *>(arg);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  job.coreSeen = xPortGetCoreID();
  job.startUs = micros();
  job.run(job);
  job.endUs = micros();
  xSemaphoreGive(job.done);
  vTaskDelete(nullptr);
}

// Runs the jobs at the same time. Returns the time from the first start to
// the last end, in microseconds.
static uint32_t runJobs(Job *jobs, int count) {
  SemaphoreHandle_t done = xSemaphoreCreateCounting(count, 0);
  configASSERT(done != nullptr);
  for (int i = 0; i < count; i++) {
    jobs[i].done = done;
    const BaseType_t created =
        xTaskCreatePinnedToCore(jobTask, "job", STACK_BYTES, &jobs[i],
                                jobs[i].priority, &jobs[i].handle, jobs[i].core);
    configASSERT(created == pdPASS);
  }
  const uint32_t base = micros();
  for (int i = 0; i < count; i++) xTaskNotifyGive(jobs[i].handle);
  for (int i = 0; i < count; i++) xSemaphoreTake(done, portMAX_DELAY);
  vSemaphoreDelete(done);
  uint32_t first = UINT32_MAX;
  uint32_t last = 0;
  for (int i = 0; i < count; i++) {
    first = min(first, jobs[i].startUs - base);
    last = max(last, jobs[i].endUs - base);
  }
  delay(20);  // the idle tasks release the memory of the deleted tasks
  return last - first;
}

// Calculation only. The loop is in the cache, so it does not use the PSRAM.
static void calculate(Job &job) {
  uint32_t x = 0;
  for (uint32_t r = 0; r < job.repeat; r++) {
    x = 2463534242u;
    for (uint32_t i = 0; i < WORK_ITERATIONS; i++) {
      x ^= x << 13;
      x ^= x >> 17;
      x ^= x << 5;
    }
  }
  job.result = x;
}

static void readPsram(Job &job) {
  uint32_t sum = 0;
  for (uint32_t r = 0; r < job.repeat * PSRAM_PASSES; r++) {
    for (size_t i = 0; i < PSRAM_WORDS; i++) sum += job.memory[i] ^ r;
  }
  job.result = sum;
}

static float ratio(uint32_t a, uint32_t b) {
  return static_cast<float>(a) / static_cast<float>(b);
}

// Tests 1 and 2: two equal blocks of work, on two cores and on one core.
static void testParallel() {
  Job alone[] = {makeJob(calculate, 1, PRIO_WORK, 2)};
  const uint32_t aloneUs = runJobs(alone, 1);

  Job two[] = {makeJob(calculate, 0, PRIO_WORK),
               makeJob(calculate, 1, PRIO_WORK)};
  const uint32_t twoUs = runJobs(two, 2);

  Job same[] = {makeJob(calculate, 1, PRIO_WORK),
                makeJob(calculate, 1, PRIO_WORK)};
  const uint32_t sameUs = runJobs(same, 2);

  const bool correct =
      two[0].result == alone[0].result && two[1].result == alone[0].result &&
      same[0].result == alone[0].result && same[1].result == alone[0].result;
  Serial.printf("1  two blocks of work: one task %.1f ms, two cores %.1f ms, "
                "speedup %.2f\n",
                aloneUs / 1000.0f, twoUs / 1000.0f, ratio(aloneUs, twoUs));
  report("two cores work in parallel (speedup 1.90 or more)",
         correct && two[0].coreSeen == 0 && two[1].coreSeen == 1 &&
             ratio(aloneUs, twoUs) >= 1.90f);
  Serial.printf("2  control, two tasks on core 1: %.1f ms, speedup %.2f\n",
                sameUs / 1000.0f, ratio(aloneUs, sameUs));
  report("two tasks on one core are not faster (speedup below 1.10)",
         correct && ratio(aloneUs, sameUs) < 1.10f);
}

// The part of test 1 that a calculation cannot show: both cores share one
// connection to the PSRAM, and the camera frames are in the PSRAM.
static void measurePsram(const uint32_t *memory) {
  Job alone[] = {makeJob(readPsram, 1, PRIO_WORK, 2, memory)};
  const uint32_t aloneUs = runJobs(alone, 1);
  Job two[] = {makeJob(readPsram, 0, PRIO_WORK, 1, memory),
               makeJob(readPsram, 1, PRIO_WORK, 1, memory + PSRAM_WORDS)};
  const uint32_t twoUs = runJobs(two, 2);
  const float megabytes = 2.0f * PSRAM_PASSES * PSRAM_WORDS * 4 / 1e6f;
  Serial.printf("1b PSRAM read: one task %.1f MB/s, two cores %.1f MB/s, "
                "speedup %.2f (measurement only)\n",
                megabytes / (aloneUs / 1e6f), megabytes / (twoUs / 1e6f),
                ratio(aloneUs, twoUs));
}

// Test 3: a timer wakes a task every 10 ms while a different task works on
// the same core.
static volatile bool working = false;
static volatile bool stopResponder = false;
static volatile uint32_t wakeUs = 0;
static volatile uint32_t wakesDuringWork = 0;
static volatile uint32_t maxLatencyUs = 0;

static void timedWork(Job &job) {
  working = true;
  calculate(job);
  working = false;
}

static void responderTask(void *arg) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (stopResponder) break;
    const uint32_t latency = micros() - wakeUs;
    if (working) {
      wakesDuringWork = wakesDuringWork + 1;
      if (latency > maxLatencyUs) maxLatencyUs = latency;
    }
  }
  xSemaphoreGive(static_cast<SemaphoreHandle_t>(arg));
  vTaskDelete(nullptr);
}

static void onTimer(void *arg) {
  wakeUs = micros();
  xTaskNotifyGive(static_cast<TaskHandle_t>(arg));
}

static uint32_t workWithResponder(UBaseType_t responderPriority) {
  SemaphoreHandle_t stopped = xSemaphoreCreateBinary();
  configASSERT(stopped != nullptr);
  stopResponder = false;
  wakesDuringWork = 0;
  maxLatencyUs = 0;
  TaskHandle_t responder = nullptr;
  configASSERT(xTaskCreatePinnedToCore(responderTask, "responder", STACK_BYTES,
                                       stopped, responderPriority, &responder,
                                       1) == pdPASS);
  esp_timer_create_args_t args = {};
  args.callback = onTimer;
  args.arg = responder;
  args.name = "wake";
  esp_timer_handle_t timer = nullptr;
  ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
  ESP_ERROR_CHECK(esp_timer_start_periodic(timer, 10000));
  Job job[] = {makeJob(timedWork, 1, PRIO_WORK)};
  const uint32_t us = runJobs(job, 1);
  ESP_ERROR_CHECK(esp_timer_stop(timer));
  delay(20);  // a callback that already started can finish
  ESP_ERROR_CHECK(esp_timer_delete(timer));
  stopResponder = true;
  xTaskNotifyGive(responder);
  xSemaphoreTake(stopped, portMAX_DELAY);
  vSemaphoreDelete(stopped);
  return us;
}

static void testPriority() {
  Job alone[] = {makeJob(timedWork, 1, PRIO_WORK)};
  const uint32_t aloneUs = runJobs(alone, 1);

  const uint32_t highUs = workWithResponder(PRIO_HIGH);
  const uint32_t expected = highUs / 10000;
  const uint32_t highWakes = wakesDuringWork;
  const uint32_t latency = maxLatencyUs;
  const float extra = (ratio(highUs, aloneUs) - 1.0f) * 100.0f;
  Serial.printf("3a higher priority: %lu of about %lu wakes during the work, "
                "longest delay %lu us, work time %+.2f %%\n",
                static_cast<unsigned long>(highWakes),
                static_cast<unsigned long>(expected),
                static_cast<unsigned long>(latency), extra);
  report("a busy task does not delay a task of higher priority (below 1 ms)",
         highWakes > 0 && highWakes + 1 >= expected && latency < 1000);
  report("a task that waits takes almost no time from the work (below 2 %)",
         extra < 2.0f);

  workWithResponder(PRIO_LOW);
  Serial.printf("3b control, lower priority: %lu wakes during the work\n",
                static_cast<unsigned long>(wakesDuringWork));
  report("a task of lower priority waits until the work ends",
         wakesDuringWork == 0);
}

// Test 4: a queue between two cores.
constexpr uint32_t QUEUE_ITEMS = 20000;
constexpr uint32_t FRAMES = 100;
static QueueHandle_t queue = nullptr;
static uint32_t queueErrors = 0;
static uint32_t framesDiscarded = 0;
static uint32_t framesReceived = 0;
static uint32_t lastFrame = 0;
static uint32_t maxSendUs = 0;

static void sendAll(Job &) {
  for (uint32_t i = 1; i <= QUEUE_ITEMS; i++) {
    xQueueSend(queue, &i, portMAX_DELAY);
  }
}

static void receiveAll(Job &) {
  for (uint32_t i = 1; i <= QUEUE_ITEMS; i++) {
    uint32_t item = 0;
    if (xQueueReceive(queue, &item, pdMS_TO_TICKS(1000)) != pdTRUE) {
      queueErrors++;
      return;
    }
    if (item != i) queueErrors++;
  }
}

// A capture task that never waits for the viewer. See AD-04.
static void sendFrames(Job &) {
  for (uint32_t frame = 1; frame <= FRAMES; frame++) {
    const uint32_t start = micros();
    while (xQueueSend(queue, &frame, 0) != pdTRUE) {
      uint32_t oldest = 0;
      if (xQueueReceive(queue, &oldest, 0) == pdTRUE) framesDiscarded++;
    }
    maxSendUs = max(maxSendUs, static_cast<uint32_t>(micros() - start));
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

static void receiveFramesSlowly(Job &) {
  uint32_t frame = 0;
  while (xQueueReceive(queue, &frame, pdMS_TO_TICKS(200)) == pdTRUE) {
    if (frame <= lastFrame) queueErrors++;
    lastFrame = frame;
    framesReceived++;
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

static void testQueue() {
  queueErrors = 0;
  queue = xQueueCreate(8, sizeof(uint32_t));
  configASSERT(queue != nullptr);
  Job all[] = {makeJob(receiveAll, 0, PRIO_WORK), makeJob(sendAll, 1, PRIO_WORK)};
  const uint32_t us = runJobs(all, 2);
  vQueueDelete(queue);
  Serial.printf("4a queue from core 1 to core 0: %lu items, %lu errors, "
                "%.1f us for each item\n",
                static_cast<unsigned long>(QUEUE_ITEMS),
                static_cast<unsigned long>(queueErrors), ratio(us, QUEUE_ITEMS));
  report("all items arrive in the correct order", queueErrors == 0);

  queueErrors = framesDiscarded = framesReceived = lastFrame = maxSendUs = 0;
  queue = xQueueCreate(2, sizeof(uint32_t));
  configASSERT(queue != nullptr);
  Job slow[] = {makeJob(receiveFramesSlowly, 0, PRIO_WORK),
                makeJob(sendFrames, 1, PRIO_WORK)};
  runJobs(slow, 2);
  vQueueDelete(queue);
  queue = nullptr;
  Serial.printf("4b slow receiver: %lu sent, %lu received, %lu discarded, "
                "longest send %lu us\n",
                static_cast<unsigned long>(FRAMES),
                static_cast<unsigned long>(framesReceived),
                static_cast<unsigned long>(framesDiscarded),
                static_cast<unsigned long>(maxSendUs));
  report("a slow receiver does not delay the sender (below 1 ms)",
         queueErrors == 0 && framesDiscarded > 0 && maxSendUs < 1000 &&
             framesReceived + framesDiscarded == FRAMES && lastFrame == FRAMES);
}

// Test 5: two cores change the same variable.
constexpr uint32_t INCREMENTS = 100000;
static volatile uint32_t counter = 0;
static SemaphoreHandle_t counterLock = nullptr;

static void countWithoutLock(Job &) {
  for (uint32_t i = 0; i < INCREMENTS; i++) counter = counter + 1;
}

static void countWithLock(Job &) {
  for (uint32_t i = 0; i < INCREMENTS; i++) {
    xSemaphoreTake(counterLock, portMAX_DELAY);
    counter = counter + 1;
    xSemaphoreGive(counterLock);
  }
}

static void testLock() {
  counter = 0;
  Job open[] = {makeJob(countWithoutLock, 0, PRIO_WORK),
                makeJob(countWithoutLock, 1, PRIO_WORK)};
  runJobs(open, 2);
  Serial.printf("5a control, no lock: counted %lu of %lu\n",
                static_cast<unsigned long>(counter),
                static_cast<unsigned long>(2 * INCREMENTS));
  report("without a lock, the two cores lose counts", counter < 2 * INCREMENTS);

  counter = 0;
  counterLock = xSemaphoreCreateMutex();
  configASSERT(counterLock != nullptr);
  Job locked[] = {makeJob(countWithLock, 0, PRIO_WORK),
                  makeJob(countWithLock, 1, PRIO_WORK)};
  const uint32_t us = runJobs(locked, 2);
  vSemaphoreDelete(counterLock);
  counterLock = nullptr;
  Serial.printf("5b with a lock: counted %lu of %lu, %.1f us for each count\n",
                static_cast<unsigned long>(counter),
                static_cast<unsigned long>(2 * INCREMENTS),
                ratio(us, 2 * INCREMENTS));
  report("with a lock, no count is lost", counter == 2 * INCREMENTS);
}

static uint32_t *psramBlock = nullptr;

void setup() {
  Serial.begin(115200);
  vTaskPrioritySet(nullptr, PRIO_COORDINATOR);
  psramBlock = static_cast<uint32_t *>(ps_malloc(2 * PSRAM_WORDS * 4));
  if (psramBlock != nullptr) {
    for (size_t i = 0; i < 2 * PSRAM_WORDS; i++) psramBlock[i] = i * 2654435761u;
  }
}

void loop() {
  static uint32_t run = 0;
  run++;
  failures = 0;
  Serial.printf("\nBEGIN threads, run %lu, %s, %d cores at %lu MHz\n",
                static_cast<unsigned long>(run), ESP.getChipModel(),
                ESP.getChipCores(),
                static_cast<unsigned long>(getCpuFrequencyMhz()));
  testParallel();
  if (psramBlock != nullptr) {
    measurePsram(psramBlock);
  } else {
    report("PSRAM memory is available", false);
  }
  testPriority();
  testQueue();
  testLock();
  Serial.printf("free heap: %lu bytes\n",
                static_cast<unsigned long>(ESP.getFreeHeap()));
  if (failures == 0) {
    Serial.println("RESULT: PASS");
  } else {
    Serial.printf("RESULT: FAIL, %d\n", failures);
  }
  delay(10000);
}
