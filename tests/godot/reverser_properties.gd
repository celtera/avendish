extends SceneTree

# A resource has editable parameters even before an AudioEffectInstance exists.
func _initialize():
    var fx = ClassDB.instantiate("avnd_avnd_reverser_fx")
    if fx == null or fx.get("Speed") != 1.0:
        printerr("AVND_SMOKE_FAIL: missing default speed")
        quit(1)
        return
    fx.set("Speed", 1.5)
    if fx.get("Speed") != 1.5:
        printerr("AVND_SMOKE_FAIL: speed edit did not stick")
        quit(1)
        return
    var outputs = {"Position": TYPE_FLOAT, "Direction": TYPE_INT,
                   "Capacity": TYPE_FLOAT, "Frozen": TYPE_BOOL}
    for key in outputs:
        if typeof(fx.get(key)) != outputs[key]:
            printerr("AVND_SMOKE_FAIL: invalid output property: ", key)
            quit(1)
            return
    print("AVND_SMOKE_OK: Reverser properties")
    quit(0)
