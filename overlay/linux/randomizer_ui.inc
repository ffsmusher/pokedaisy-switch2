// Included by library.c so the randomizer shares the Tools controller, hit
// targets and scrolling. Only the worker touches the ROM and its output.
enum random_stage { RAND_PICK, RAND_OPTIONS, RAND_CONFIRM, RAND_BUSY, RAND_RESULT };
static struct {
  enum random_stage stage;
  int indices[MAX_GAMES], count, pick, hint;
  int rows[R_OPTION_COUNT + 1], rowCount;
  char path[PATH_MAX], title[96], result[192];
  struct random_options config;
  SDL_Thread *worker;
  SDL_atomic_t finished;
  bool success;
} rz;

static void randomizer_stage(enum random_stage stage) {
  rz.stage = stage;
  tool_list_reset();
  tl.count = 0;
}

static void randomizer_open(void) {
  rz.count = 0;
  rz.success = false;
  for (int i = 0; i < gameCount && rz.count < MAX_GAMES; ++i) {
    enum console kind = games[i].console;
    if (kind == C_GB || kind == C_GBC || kind == C_GBA || kind == C_DS)
      rz.indices[rz.count++] = i;
  }
  randomizer_stage(RAND_PICK);
}

static void randomizer_choose(void) {
  if (tl.cursor < 0 || tl.cursor >= rz.count) return;
  rz.pick = tl.cursor;
  const struct game *game = &games[rz.indices[rz.pick]];
  snprintf(rz.path, sizeof rz.path, "%s", game->path);
  snprintf(rz.title, sizeof rz.title, "%s", game->title);
  rz.hint = game->console == C_DS ? 4 : game->console == C_GBA ? 3 : 1;
  rz.config = (struct random_options){{[R_WILD]=2, [R_TRAINERS]=1, [R_STRENGTH]=1, [R_NO_LEGENDS]=1},
                                     (uint32_t)SDL_GetPerformanceCounter() % 1000000u};
  rz.rowCount = 0;
  rz.rows[rz.rowCount++] = R_OPTION_COUNT; // Seed
  for (int i = 0; i < R_OPTION_COUNT; i++)
    if (i != R_ABILITIES || rz.hint >= 3) rz.rows[rz.rowCount++] = i;
  randomizer_stage(RAND_OPTIONS);
}

static void randomizer_change(int delta) {
  if (tl.cursor < 0 || tl.cursor >= rz.rowCount) return;
  int id = rz.rows[tl.cursor];
  if (id == R_OPTION_COUNT) {
    rz.config.seed = (rz.config.seed + 1000000 + delta) % 1000000;
    return;
  }
  int n = id == R_WILD || id == R_WILD_LEVEL || id == R_TRAIN_LEVEL ? 4 : 2;
  rz.config.value[id] = (rz.config.value[id] + n + delta) % n;
}

static int randomizer_worker(void *unused) {
  (void)unused;
  rz.success = random_copy(rz.path, rz.hint, &rz.config, rz.result, sizeof rz.result);
  SDL_AtomicSet(&rz.finished, 1);
  return 0;
}

static void randomizer_join(void) {
  if (rz.worker) SDL_WaitThread(rz.worker, NULL);
  rz.worker = NULL;
}

static void randomizer_select(void) {
  if (rz.stage == RAND_PICK) randomizer_choose();
  else if (rz.stage == RAND_OPTIONS) randomizer_change(1);
}

static void randomizer_button(void) {
  switch (rz.stage) {
    case RAND_PICK: randomizer_choose(); break;
    case RAND_OPTIONS: randomizer_stage(RAND_CONFIRM); break;
    case RAND_CONFIRM:
      SDL_AtomicSet(&rz.finished, 0);
      rz.success = false;
      rz.worker = SDL_CreateThread(randomizer_worker, "randomizer", NULL);
      if (!rz.worker) {
        snprintf(rz.result, sizeof rz.result, "Could not start the randomizer.");
        randomizer_stage(RAND_RESULT);
      } else randomizer_stage(RAND_BUSY);
      break;
    case RAND_RESULT:
      if (rz.success) tool_close();
      else randomizer_stage(RAND_OPTIONS);
      break;
    case RAND_BUSY: break;
  }
}

static void randomizer_back(void) {
  if (rz.stage == RAND_BUSY) return;
  if (rz.stage == RAND_OPTIONS) {
    randomizer_stage(RAND_PICK);
    tl.cursor = rz.pick;
  } else if (rz.stage == RAND_CONFIRM || (rz.stage == RAND_RESULT && !rz.success))
    randomizer_stage(RAND_OPTIONS);
  else tool_close();
}

static void randomizer_row(int i, struct tool_row *r) {
  if (rz.stage == RAND_PICK) {
    const struct game *game = &games[rz.indices[i]];
    const char *label = game->console == C_GBA ? "GBA" : game->console == C_DS ? "DS" :
                        game->console == C_GBC ? "GBC" : "GB";
    snprintf(r->text, sizeof r->text, "%s", game->title);
    snprintf(r->side, sizeof r->side, "%s", label);
    return;
  }
  static const char *const names[] = {
    "Wild encounters", "Trainer teams", "Similar strength", "Exclude legendaries",
    "Avoid wild duplicates", "Keep trainer types", "Shuffle base stats", "Random abilities",
    "Wild levels", "Trainer levels", "Random starters (except Yellow)", "Seed"
  };
  static const char *const wild[] = {"OFF", "RANDOM", "PER AREA", "GLOBAL"};
  static const char *const level[] = {"ORIGINAL", "+10%", "+25%", "+50%"};
  int id = rz.rows[i];
  snprintf(r->text, sizeof r->text, "%s", names[id]);
  if (id == R_OPTION_COUNT) snprintf(r->side, sizeof r->side, "%06u", (unsigned)rz.config.seed);
  else {
    int val = rz.config.value[id];
    const char *label = id == R_WILD ? wild[val] :
                        id == R_WILD_LEVEL || id == R_TRAIN_LEVEL ? level[val] : val ? "ON" : "OFF";
    snprintf(r->side, sizeof r->side, "%s", label);
  }
}

static void randomizer_draw(struct pd_canvas *c) {
  if (rz.stage == RAND_BUSY && SDL_AtomicGet(&rz.finished)) {
    randomizer_join();
    randomizer_stage(RAND_RESULT);
  }
  struct tool_button button = {"SELECT", 0, true, false};
  char seed[32];
  snprintf(seed, sizeof seed, "SEED %06u", (unsigned)rz.config.seed);
  if (rz.stage == RAND_PICK) {
    button.off = !rz.count;
    tool_page(c, "CHOOSE A GAME", "GEN 1-5", rz.count, randomizer_row, "No games found.",
              "Add a game to DATA/roms/.", "Original English releases only.", false, &button, 1);
  } else if (rz.stage == RAND_OPTIONS) {
    button.label = "NEXT";
    tool_page(c, rz.title, seed, rz.rowCount, randomizer_row, "", NULL,
              tl.cursor == 0 ? "Left/right: seed   X: new seed   START: next" : "A: change   START: next   B: back",
              false, &button, 1);
  } else if (rz.stage == RAND_CONFIRM) {
    button.label = "CREATE COPY";
    tool_page(c, rz.title, seed, 0, NULL, "Create a randomized copy?",
              "The new game will appear beside the original. Your ROM and saves stay unchanged.",
              "START: create   B: back", false, &button, 1);
  } else if (rz.stage == RAND_BUSY) {
    tool_page(c, rz.title, seed, 0, NULL, "Checking and copying the game...",
              "Large DS games can take a while. Keep the SD card inserted.", NULL, false, NULL, 0);
  } else {
    button.label = rz.success ? "DONE" : "BACK";
    tool_page(c, rz.success ? "COPY READY" : "COULD NOT CREATE COPY", seed, 0, NULL, rz.result,
              NULL, NULL, false, &button, 1);
  }
}
