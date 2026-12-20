#include "miitopia_grub_names.h"
#include "miitopia_save.h"

// Exact 196-item internal Grub table (common.sav 0x002C..0x00EF),
// verified against US Miitopia 3DS Dish.csv + dish_name.msbt and hardware spot-checks.
static const char* const kGrubNames[MIITOPIA_GRUB_COUNT] = {
    "Slime Jelly", // [  0] 0x002C
    "Slime Jelly *", // [  1] 0x002D
    "Slime Jelly **", // [  2] 0x002E
    "Golem Steak", // [  3] 0x002F
    "Golem Steak *", // [  4] 0x0030
    "Golem Steak **", // [  5] 0x0031
    "Goblin Ham", // [  6] 0x0032
    "Goblin Ham *", // [  7] 0x0033
    "Goblin Ham **", // [  8] 0x0034
    "Butterfly Honey", // [  9] 0x0035
    "Butterfly Honey *", // [ 10] 0x0036
    "Butterfly Honey **", // [ 11] 0x0037
    "Banshee Tears", // [ 12] 0x0038
    "Banshee Tears *", // [ 13] 0x0039
    "Banshee Tears **", // [ 14] 0x003A
    "Mushroom Saute", // [ 15] 0x003B
    "Mushroom Saute *", // [ 16] 0x003C
    "Mushroom Saute **", // [ 17] 0x003D
    "Gorilla Protein", // [ 18] 0x003E
    "Gorilla Protein *", // [ 19] 0x003F
    "Gorilla Protein **", // [ 20] 0x0040
    "Cake", // [ 21] 0x0041
    "Strata Sundae", // [ 22] 0x0042
    "Strata Sundae *", // [ 23] 0x0043
    "Strata Sundae **", // [ 24] 0x0044
    "Cotton Candy", // [ 25] 0x0045
    "Cotton Candy *", // [ 26] 0x0046
    "Cotton Candy **", // [ 27] 0x0047
    "Choc Rock", // [ 28] 0x0048
    "Choc Rock *", // [ 29] 0x0049
    "Choc Rock **", // [ 30] 0x004A
    "Bitingly Bitter Tea", // [ 31] 0x004B
    "Bitingly Bitter Tea *", // [ 32] 0x004C
    "Bitingly Bitter Tea **", // [ 33] 0x004D
    "Devil's Food Cake", // [ 34] 0x004E
    "Devil's Food Cake *", // [ 35] 0x004F
    "Devil's Food Cake **", // [ 36] 0x0050
    "Roast Griffin", // [ 37] 0x0051
    "Roast Griffin *", // [ 38] 0x0052
    "Roast Griffin **", // [ 39] 0x0053
    "Mummy Jerky", // [ 40] 0x0054
    "Mummy Jerky *", // [ 41] 0x0055
    "Mummy Jerky **", // [ 42] 0x0056
    "BBQ Scorpion", // [ 43] 0x0057
    "BBQ Scorpion *", // [ 44] 0x0058
    "BBQ Scorpion **", // [ 45] 0x0059
    "Fried Cobra", // [ 46] 0x005A
    "Fried Cobra *", // [ 47] 0x005B
    "Fried Cobra **", // [ 48] 0x005C
    "Cactus Juice", // [ 49] 0x005D
    "Cactus Juice *", // [ 50] 0x005E
    "Cactus Juice **", // [ 51] 0x005F
    "Art Cookie", // [ 52] 0x0060
    "Art Cookie *", // [ 53] 0x0061
    "Art Cookie **", // [ 54] 0x0062
    "Hieroglyph Toast", // [ 55] 0x0063
    "Hieroglyph Toast *", // [ 56] 0x0064
    "Hieroglyph Toast **", // [ 57] 0x0065
    "Penguin Treat", // [ 58] 0x0066
    "Penguin Treat *", // [ 59] 0x0067
    "Penguin Treat **", // [ 60] 0x0068
    "Forest Nuts", // [ 61] 0x0069
    "Forest Nuts *", // [ 62] 0x006A
    "Forest Nuts **", // [ 63] 0x006B
    "Tornado Lemonade", // [ 64] 0x006C
    "Tornado Lemonade *", // [ 65] 0x006D
    "Tornado Lemonade **", // [ 66] 0x006E
    "Snowmilk", // [ 67] 0x006F
    "Snowmilk *", // [ 68] 0x0070
    "Snowmilk **", // [ 69] 0x0071
    "Dynastic Soup", // [ 70] 0x0072
    "Dynastic Soup *", // [ 71] 0x0073
    "Dynastic Soup **", // [ 72] 0x0074
    "Icy Mints", // [ 73] 0x0075
    "Icy Mints *", // [ 74] 0x0076
    "Icy Mints **", // [ 75] 0x0077
    "Iceberg Salad", // [ 76] 0x0078
    "Iceberg Salad *", // [ 77] 0x0079
    "Iceberg Salad **", // [ 78] 0x007A
    "Royal Roast", // [ 79] 0x007B
    "Cheesecake", // [ 80] 0x007C
    "Beefburger", // [ 81] 0x007D
    "Beefburger *", // [ 82] 0x007E
    "Beefburger **", // [ 83] 0x007F
    "Fluffy Marshmallows", // [ 84] 0x0080
    "Fluffy Marshmallows *", // [ 85] 0x0081
    "Fluffy Marshmallows **", // [ 86] 0x0082
    "Hobgob Doughnuts", // [ 87] 0x0083
    "Hobgob Doughnuts *", // [ 88] 0x0084
    "Hobgob Doughnuts **", // [ 89] 0x0085
    "Steamed Snails", // [ 90] 0x0086
    "Steamed Snails *", // [ 91] 0x0087
    "Steamed Snails **", // [ 92] 0x0088
    "Turkey Curry", // [ 93] 0x0089
    "Turkey Curry *", // [ 94] 0x008A
    "Turkey Curry **", // [ 95] 0x008B
    "Spider Roll", // [ 96] 0x008C
    "Spider Roll *", // [ 97] 0x008D
    "Spider Roll **", // [ 98] 0x008E
    "Tomato Spaghetti", // [ 99] 0x008F
    "Tomato Spaghetti *", // [100] 0x0090
    "Tomato Spaghetti **", // [101] 0x0091
    "Frog Juice", // [102] 0x0092
    "Frog Juice *", // [103] 0x0093
    "Frog Juice **", // [104] 0x0094
    "Baby Food", // [105] 0x0095
    "Baby Food *", // [106] 0x0096
    "Baby Food **", // [107] 0x0097
    "Bone Biscuit", // [108] 0x0098
    "Bone Biscuit *", // [109] 0x0099
    "Bone Biscuit **", // [110] 0x009A
    "Bomble Gum", // [111] 0x009B
    "Bomble Gum *", // [112] 0x009C
    "Bomble Gum **", // [113] 0x009D
    "Hell Dog", // [114] 0x009E
    "Hell Dog *", // [115] 0x009F
    "Hell Dog **", // [116] 0x00A0
    "Flaming Chilli Soup", // [117] 0x00A1
    "Flaming Chilli Soup *", // [118] 0x00A2
    "Flaming Chilli Soup **", // [119] 0x00A3
    "Sword Sashimi", // [120] 0x00A4
    "Sword Sashimi *", // [121] 0x00A5
    "Sword Sashimi **", // [122] 0x00A6
    "Shield Gratin", // [123] 0x00A7
    "Shield Gratin *", // [124] 0x00A8
    "Shield Gratin **", // [125] 0x00A9
    "Elven Potion", // [126] 0x00AA
    "Sharp Stew", // [127] 0x00AB
    "Sharp Stew *", // [128] 0x00AC
    "Sharp Stew **", // [129] 0x00AD
    "Roast Lizard Tail", // [130] 0x00AE
    "Roast Lizard Tail *", // [131] 0x00AF
    "Roast Lizard Tail **", // [132] 0x00B0
    "Pixel Grub", // [133] 0x00B1
    "Pixel Grub *", // [134] 0x00B2
    "Pixel Grub **", // [135] 0x00B3
    "Robojuice", // [136] 0x00B4
    "Robojuice *", // [137] 0x00B5
    "Robojuice **", // [138] 0x00B6
    "Alien Gummy Candy", // [139] 0x00B7
    "Alien Gummy Candy *", // [140] 0x00B8
    "Alien Gummy Candy **", // [141] 0x00B9
    "Rock Candy", // [142] 0x00BA
    "Rock Candy *", // [143] 0x00BB
    "Rock Candy **", // [144] 0x00BC
    "Tenderized Tartare", // [145] 0x00BD
    "Tenderized Tartare *", // [146] 0x00BE
    "Tenderized Tartare **", // [147] 0x00BF
    "Fragrant Tea", // [148] 0x00C0
    "Fragrant Tea *", // [149] 0x00C1
    "Fragrant Tea **", // [150] 0x00C2
    "Sandwich", // [151] 0x00C3
    "Sandwich *", // [152] 0x00C4
    "Sandwich **", // [153] 0x00C5
    "Space Food", // [154] 0x00C6
    "Space Food *", // [155] 0x00C7
    "Space Food **", // [156] 0x00C8
    "Snurp Radish", // [157] 0x00C9
    "Snurp Radish *", // [158] 0x00CA
    "Snurp Radish **", // [159] 0x00CB
    "Mouse Treat", // [160] 0x00CC
    "Mouse Treat *", // [161] 0x00CD
    "Mouse Treat **", // [162] 0x00CE
    "Ultimate Delicacy", // [163] 0x00CF
    "Ultimate Delicacy *", // [164] 0x00D0
    "Ultimate Delicacy **", // [165] 0x00D1
    "Devil Protein", // [166] 0x00D2
    "Devil Protein *", // [167] 0x00D3
    "Devil Protein **", // [168] 0x00D4
    "Snake Meuniere", // [169] 0x00D5
    "Snake Meuniere *", // [170] 0x00D6
    "Snake Meuniere **", // [171] 0x00D7
    "Warming Soup", // [172] 0x00D8
    "Doggy Doughnut", // [173] 0x00D9
    "Doggy Doughnut *", // [174] 0x00DA
    "Doggy Doughnut **", // [175] 0x00DB
    "Puppet Pepper", // [176] 0x00DC
    "Puppet Pepper *", // [177] 0x00DD
    "Puppet Pepper **", // [178] 0x00DE
    "Hamburger", // [179] 0x00DF
    "Hamburger *", // [180] 0x00E0
    "Hamburger **", // [181] 0x00E1
    "Doner Kebab", // [182] 0x00E2
    "Geothermal Pizza", // [183] 0x00E3
    "Mysterious Crepe", // [184] 0x00E4
    "Frozen Ready Meal", // [185] 0x00E5
    "Guitar Pick Nachos", // [186] 0x00E6
    "Guitar Pick Nachos *", // [187] 0x00E7
    "Guitar Pick Nachos **", // [188] 0x00E8
    "Fluffy Omelette", // [189] 0x00E9
    "Fluffy Omelette *", // [190] 0x00EA
    "Fluffy Omelette **", // [191] 0x00EB
    "Dragon Fruit", // [192] 0x00EC
    "Dragon Fruit *", // [193] 0x00ED
    "Dragon Fruit **", // [194] 0x00EE
    "Grilled Mahimahi" // [195] 0x00EF
};

const char* getGrubName(int index) {
    if (index < 0 || index >= MIITOPIA_GRUB_COUNT) return "Unknown Grub";
    return kGrubNames[index];
}
