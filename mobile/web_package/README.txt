TreeSheets for the browser
==========================

Start it on your computer:

  Windows        Double-click start.bat. If Windows warns about it, choose
                 "More info" and "Run anyway".
  Linux, macOS   Run "sh start.sh" in a terminal, in this folder. This needs
                 Python 3.

Your browser then opens http://localhost:8123. Keep the window of the script
open while you use TreeSheets, and close it afterwards. Only your own computer
can reach this address, and your documents stay on it. Opening app/index.html
directly doesn't work, as browsers don't run such apps from files.

Or put it on a web server, for others to use it too: copy the folder "app" to
it, under any name. It only takes a server for static files, but with HTTPS, as
browsers otherwise give no access to the clipboard and keep no unsaved changes.

More about TreeSheets: https://github.com/aardappel/treesheets
