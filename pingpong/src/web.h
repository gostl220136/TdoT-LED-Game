// Web page on each ESP: the score and the settings, from the point of view of
// the player at that board.
//
//   Player 1 (master): http://192.168.4.1     Player 2 (slave): http://192.168.4.2
//
// The server runs in its own task on the other CPU core, so a slow phone can
// never hold up the ball. The game loop hands it a snapshot with webPublish().
#pragma once

#include "game.h"
#include "net.h"
#include "protocol.h"

struct WebSnapshot {
  tennis::View view;
  proto::Rules rules;
  bool haveGame;  // the slave has game state from the master (always true on the master)
  bool linkUp;    // master: the slave is connected; slave: the master is reachable
  LinkStats link; // how well the link between the boards works
};

// Starts the server. restartReason is shown on the page.
void webBegin(const char* restartReason);

// Called from the game loop with the latest state.
void webPublish(const WebSnapshot& snapshot);
