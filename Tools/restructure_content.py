import json

R = "/Game/BattlegroundClone"
DRY = True
ONLY = []
SKIP = ["/Game/Maps"]


def T(n, a):
    return execute_tool(n, json.dumps(a))["returnValue"]


def find(f):
    return T("editor_toolset.toolsets.asset.AssetTools.find_assets", {"folder_path": f, "name": "", "recursive": True})


def exists(p):
    return T("editor_toolset.toolsets.asset.AssetTools.exists", {"path": p})


def move(a, b):
    return T("editor_toolset.toolsets.asset.AssetTools.move", {"path": a, "new_path": b})


FOLDERS = [
    ("/Game/Blueprints/Core", R + "/Core/GameModes"),
    ("/Game/Maps", R + "/Core/Maps"),
    ("/Game/Physics/PhysicalMaterials", R + "/Core/PhysicalMaterials"),
    ("/Game/Characters/Mannequins/CustomAnims/Consumables/Dive", R + "/Character/Animations/Dive"),
    ("/Game/Characters/Mannequins/CustomAnims/Consumables/Drink", R + "/Character/Animations/Consumable"),
    ("/Game/Characters/Mannequins/CustomAnims/Consumables/Prone", R + "/Character/Animations/Prone"),
    ("/Game/Characters/Mannequins/CustomAnims", R + "/Character/Animations/Falling"),
    ("/Game/Sounds/Steps", R + "/Character/Audio/Footstep"),
    ("/Game/Blueprints/Combat", R + "/Combat"),
    ("/Game/Niagara/Projectiles", R + "/Combat/FX"),
    ("/Game/Blueprints/Weapons/Materials", R + "/Weapon/Scope/Materials"),
    ("/Game/Blueprints/Weapons/Meshes", R + "/Weapon/Scope/Meshes"),
    ("/Game/Item/Meshes", R + "/Weapon/Pickups/Meshes"),
    ("/Game/Item/Texture", R + "/Weapon/Icons"),
    ("/Game/Sounds/Weapons", R + "/Weapon/Audio"),
    ("/Game/Niagara/Weapons", R + "/Weapon/FX"),
    ("/Game/Items/BluePrints", R + "/Interaction/Item"),
    ("/Game/Items/Meshes", R + "/Interaction/Item/Meshes"),
    ("/Game/Blueprints/Zone", R + "/Zone"),
    ("/Game/Materials/Zone", R + "/Zone"),
    ("/Game/Input", R + "/Input"),
    ("/Game/UI/Fonts", R + "/UI/Common/Fonts"),
    ("/Game/UI/Map", R + "/UI/Map"),
]

ASSETS = {
    "/Game/Blueprints/Drop/BP_DropPlayerController": R + "/Core",
    "/Game/Materials/M_Invisible": R + "/Core/Materials",
    "/Game/Materials/M_LobbyGround": R + "/Core/Materials",
    "/Game/Blueprints/Character/BP_DropCharacter": R + "/Character",
    "/Game/Blueprints/Character/BP_AICharacter": R + "/AI",
    "/Game/Blueprints/Interaction/BP_LootContainer": R + "/Interaction",
    "/Game/Data/DT_Items": R + "/Interaction/Item",
    "/Game/Blueprints/Drop/BP_AirPlane": R + "/Drop",
}
for n in ["BP_AR4", "BP_AWP", "BP_KA47", "BP_Knife", "BP_WeaponBase"]:
    ASSETS["/Game/Blueprints/Weapons/" + n] = R + "/Weapon"
for n in ["BP_AR4Pickup", "BP_AWPPickup", "BP_KA47Pickup", "BP_KnifePickup"]:
    ASSETS["/Game/Blueprints/Weapons/" + n] = R + "/Weapon/Pickups"
for n in ["BGM_Propeller", "SA_Propeller", "BGM_Falling", "BGM_VerticalDive", "BGM_PUBG_ParachuteLanding"]:
    ASSETS["/Game/Sounds/Music/" + n] = R + "/Drop/Audio"
for n in ["BGM_BattleRoyal_Victory", "BGM_AllGuns_FullAuto", "Dungeons_EndBossBattle"]:
    ASSETS["/Game/Sounds/Music/" + n] = R + "/Audio/Music"

UI_MAP = {
    "HUD": ["WBP_DropHUD", "WBP_HealthBar", "WBP_DynamicCrosshair", "WBP_CenterNotification", "WBP_InteractPrompt",
            "WBP_ParachutePrompt", "WBP_ItemUseProgress", "WBP_GameOver", "WBP_Victory", "M_CompassBar",
            "M_CompassTicks", "M_RadialProgress", "crosshairs_AR4", "bullets"],
    "Map": ["WBP_WorldMap", "WBP_MapLabel", "WBP_MapMarker", "M_FlightArrow", "M_FlightPathLine", "M_FOVWedge",
            "RT_MinimapA", "T_MinimapA", "T_MapPin"],
    "Menu": ["WBP_MainMenu", "WBP_Lobby"],
    "Inventory": ["WBP_Inventory", "WBP_EquipSlot", "WBP_LootItemRow", "WBP_ItemContextMenu", "WBP_AttachmentSlot",
                  "BP_BagItemDragOp"],
    "Weapon": ["WBP_WeaponSlot", "WBP_WeaponTooltip", "WBP_ScopeOverlay", "WBP_SniperScope", "SniperCrossHair",
               "BP_WeaponSlotDragOp", "M_CharacterPreview"],
}
for sub, names in UI_MAP.items():
    for n in names:
        ASSETS["/Game/UI/" + n] = R + "/UI/" + sub


def pkg(p):
    return p.split(".")[0]


def build():
    m = []
    seen = set()
    for s, d in FOLDERS:
        for p in find(s):
            p = pkg(p)
            if p in seen:
                continue
            seen.add(p)
            m.append((p, d + p[len(s):]))
    for s, d in ASSETS.items():
        m.append((s, d + "/" + s.rsplit("/", 1)[1]))
    if ONLY:
        m = [x for x in m if any(x[0].startswith(k) for k in ONLY)]
    return [x for x in m if not any(x[0].startswith(k) for k in SKIP)]


def run():
    m = build()
    missing = [s for s, _ in m if not exists(s)]
    ds = [d for _, d in m]
    dup = sorted(set(d for d in ds if ds.count(d) > 1))
    if DRY or missing or dup:
        return {"n": len(m), "missing": missing, "dup": dup, "moves": m if DRY else []}
    fail = []
    for s, d in m:
        try:
            if not move(s, d):
                fail.append(s)
        except Exception as e:
            fail.append(s + " :: " + str(e)[:200])
    return {"n": len(m), "fail": fail}
