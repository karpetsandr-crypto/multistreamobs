//go:build tools

// Держит gomobile в зависимостях, чтобы сборка брала ту же версию.
package obslink

import _ "golang.org/x/mobile/bind"
