#pragma once
#include "Shortcuts.h"
#include "core/AppSettings.h"
#include "core/Playlist.h"

class QWidget;
class QDialog;
class RemoteControl;

namespace Dialogs {
// Okna sa budowane osobno od wywolania, zeby dalo sie zrobic ich zrzut w testach. true = zatwierdzone.
// Section: do ktorej czesci Ustawien przewinac okno po otwarciu.
enum class Section { Top, Remote, Keys };
bool settings(QWidget* parent, Settings& s, ShortcutMap& keys, RemoteControl* control, Section section = Section::Top,
              const QString& screenshot = {});
bool clip(QWidget* parent, Clip& c, double fps);
}
