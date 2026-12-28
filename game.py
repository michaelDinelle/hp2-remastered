"""What is particular to this game. Everything else in tools/, src/ and remaster.py is the same as in hp1-remastered."""

NAME = 'Chamber of Secrets'
TITLE = 'Harry Potter and the Chamber of Secrets'
YEAR = '2002'
FILE = 'chamber'  # part of the name of a disc image
KEY = 'chamber'  # the program, the bundle identifier
# The engine's libraries, and where each one goes. Those with a free address of their own keep it.
LIBRARIES = {
    'Core': 0x10100000,
    'Engine': 0x10300000,
    'Fire': 0x10A00000,
    'Render': 0x10B00000,
    'D3DDrv': 0x10C00000,
    'ALAudio': 0x10C80000,
    'Editor': 0x10E00000,
    'Window': 0x11000000,
    'WinDrv': 0x11100000,
}
FIRE_LOOPS = 0x15790  # Fire's inner loops lie among its data from here on, because they rewrite themselves while they run
KNOWN = '077e9c074d96e2c7f5ce754e789f3c30af89c47cf9dab231893d19f9a21c8116'  # the checksum of those libraries in the edition that is understood
ICON = 'icon'  # which of tools/ paints the app's icon
# What our pages are made of: tools/skin.py. cut: of a crest that is a tile, how much at its edges is not the crest;
# rim, wood: what is cut off a frame, and how much of the rest is wood (src/game.h has it, too)
SKIN = {'stone': 'DungeonStonewall', 'crest': 'snakeface_DQ', 'cut': 19, 'light': (0.72, 0.92, 0.80), 'frame': 'blenheim', 'rim': 0, 'wood': 17 / 128, 'night': 0.38, 'gild': 0.72, 'pages': False}
STORY = '''010/Adv1Willow 020/Entryhall_hub 030/Ch1Rictusempra 035/Grounds_hub 040/Quidditch 045/Grandstaircase_hub 050/Adv3DungeonQuest
060/Ch2Skurge 070/Duel01 080/Grounds_hub 090/Ch3Diffindo 095/Adv4Greenhouse 100/Grandstaircase_hub 110/Adv6Goyle 115/Adv7SlythComRoom
120/Grounds_hub 130/Ch4Spongify 140/Sepia_Hallway 145/Entryhall_hub 150/Grounds_Night 150/Adv8Forest 150/Adv9Aragog 160/Adv11aCorridor
170/Adv11bSecrets 170/Adv12Chamber 180/GreatHall_G'''  # tests/story.py
