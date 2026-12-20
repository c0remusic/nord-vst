"""Open Blender with the MCP server listening, so a session can drive it.

    "/c/Program Files/Blender Foundation/Blender 5.2/blender.exe" --python tools/blender/start_mcp.py &

**The order matters and the server is silent about why.** Network access has to
be granted before the extension is enabled, and the extension enabled before
the operator exists; run out of order, `blmcp.server_start` is simply not there
and Blender opens looking perfectly healthy with nothing listening. The log line
to look for is `Info: MCP server started on localhost:9876`. `netstat` shows
nothing useful and is not worth consulting.

Recorded in `.remember/remember.md` since 2026-08-18 and kept as prose until
now, which meant retyping it. It is four calls; it belongs in a file.
"""

import bpy

ADDON = 'bl_ext.user_default.mcp'


def main():
    prefs = bpy.context.preferences
    prefs.system.use_online_access = True

    if ADDON not in prefs.addons:
        bpy.ops.preferences.addon_enable(module=ADDON)

    addon = prefs.addons.get(ADDON)
    if addon is not None and hasattr(addon.preferences, 'use_autostart'):
        addon.preferences.use_autostart = True

    bpy.ops.blmcp.server_start()
    bpy.ops.wm.save_userpref()
    print('MCP requested on localhost:9876')


if __name__ == '__main__':
    main()
