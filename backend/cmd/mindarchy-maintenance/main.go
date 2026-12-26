// mindarchy-maintenance applies explicit, per-map history retention.
package main

import (
	"log"
	"os"

	"mindarchy/backend/internal/app"
)

func main() {
	if err := app.Maintenance(os.Args[1:]); err != nil {
		log.Fatal(err)
	}
}
