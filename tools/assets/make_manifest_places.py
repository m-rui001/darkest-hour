#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""生成 tools/assets/manifest_places.json（一次性脚本，可改数据后重跑）。"""
import json, os

# id: (queries, require)
P = {
 "admiralty_boardroom": (["Admiralty Board Room London", "Admiralty building London 1940", "Whitehall Admiralty interior"], ["admiralty"]),
 "admiralty_map_room": (["Admiralty map room", "Admiralty plotting room", "Admiralty building London 1940"], ["admiralty"]),
 "admiralty_exterior": (["Admiralty building London 1940", "Whitehall Admiralty", "Admiralty House London"], ["admiralty"]),
 "cabinet_room": (["Cabinet Room 10 Downing Street", "Downing Street Cabinet Room 1940", "Cabinet Room Downing Street"], ["cabinet"]),
 "no10_study": (["10 Downing Street interior", "Downing Street study", "10 Downing Street room"], ["downing"]),
 "no10_bedroom": (["10 Downing Street bedroom", "Downing Street bedroom", "bedroom 1940 Britain"], ["bedroom", "downing"]),
 "no10_bathroom": (["bathroom 1940", "1930s bathroom interior", "bathroom England 1940"], ["bathroom"]),
 "no10_garden": (["Downing Street garden", "10 Downing Street garden", "garden 10 Downing Street"], ["garden"]),
 "no10_dining": (["10 Downing Street dining room", "Downing Street dining room", "dining room 1940 Britain"], ["dining", "downing"]),
 "storeys_gate": (["Storey's Gate London", "Board of Trade building London", "Storey's Gate Westminster"], ["storey", "board of trade"]),
 "map_room": (["Churchill War Rooms map room", "Cabinet War Rooms map", "Churchill War Rooms interior"], ["map", "war rooms"]),
 "war_cabinet_room": (["Cabinet War Rooms", "Churchill War Rooms interior", "War Cabinet room 1940"], ["war rooms", "cabinet war"]),
 "chequers_drawing": (["Chequers house Buckinghamshire interior", "Chequers drawing room", "Chequers Buckinghamshire"], ["chequers"]),
 "chequers_dining": (["Chequers dining room", "Chequers house Buckinghamshire interior", "Chequers Buckinghamshire"], ["chequers"]),
 "chequers_garden": (["Chequers garden", "Chequers house Buckinghamshire", "Chequers Buckinghamshire garden"], ["chequers"]),
 "chartwell_garden": (["Chartwell garden", "Chartwell house Kent", "Chartwell Kent garden"], ["chartwell"]),
 "chartwell_pond": (["Chartwell lake", "Chartwell goldfish pond", "Chartwell garden pond"], ["chartwell"]),
 "chartwell_studio": (["Chartwell studio", "Chartwell house Kent", "Churchill painting studio Chartwell"], ["chartwell", "studio"]),
 "chartwell_swing": (["Chartwell swing", "Chartwell garden", "Chartwell house Kent"], ["chartwell"]),
 "chartwell_terrace": (["Chartwell terrace", "Chartwell house Kent", "Chartwell garden"], ["chartwell"]),
 "marrakech_villa": (["Marrakech 1940", "Marrakech Koutoubia", "Morocco Marrakech street"], ["marrakech", "maroc", "morocco"]),
 "commons_chamber": (["House of Commons chamber 1940", "House of Commons interior", "House of Commons chamber"], ["commons"]),
 "commons_lobby": (["Members Lobby House of Commons", "House of Commons lobby", "House of Commons interior"], ["commons"]),
 "buckingham_palace": (["Buckingham Palace 1940", "Buckingham Palace front", "Buckingham Palace 1939"], ["buckingham"]),
 "whitehall": (["Whitehall 1940", "Whitehall street London", "Whitehall London 1939"], ["whitehall"]),
 "east_end_street": (["East End London 1940", "London Blitz street 1940", "bombed street London 1941"], ["london", "blitz", "bomb"]),
 "st_pauls": (["St Paul's Cathedral 1940", "St Paul's Survives", "St Paul's Cathedral London 1941"], ["paul"]),
 "coventry_cathedral": (["Coventry Cathedral ruins 1940", "Coventry Blitz", "Coventry 1940"], ["coventry"]),
 "dunkirk_beach": (["Dunkirk 1940 evacuation", "Dunkirk beach 1940", "Dunkirk 1940"], ["dunkirk"]),
 "calais": (["Calais 1940", "Calais harbour", "Calais 1939"], ["calais"]),
 "paris_quai_dorsay": (["Quai d'Orsay Paris", "Paris 1940 street", "Paris 1940"], ["orsay", "paris"]),
 "bordeaux": (["Bordeaux 1940", "Bordeaux harbour", "Bordeaux 1939"], ["bordeaux"]),
 "mers_el_kebir": (["Mers-el-Kebir 1940", "French battleship 1940", "Mers el Kebir"], ["mers", "battleship", "cuirass"]),
 "uxbridge_ops": (["RAF operations room 1940", "Uxbridge RAF", "fighter command operations room"], ["operations", "raf", "uxbridge", "fighter"]),
 "bletchley_hut": (["Bletchley Park hut", "Bletchley Park 1940", "Bletchley Park"], ["bletchley"]),
 "hospital": (["British hospital ward 1940", "wartime hospital", "hospital ward 1939"], ["hospital", "ward"]),
 "nursing_home": (["English country house 1930s", "nursing home 1940", "country house interior England 1930"], ["house", "home", "interior"]),
 "train": (["British train compartment 1940", "steam train interior", "railway carriage interior 1939"], ["train", "carriage", "compartment", "railway"]),
 "plane": (["Avro York aircraft", "RAF transport aircraft interior", "RAF aircraft 1943"], ["avro", "york", "aircraft", "raf"]),
 "cairo": (["Cairo 1940", "Cairo street 1940", "Cairo Egypt 1939"], ["cairo"]),
 "alexandria": (["Alexandria harbour 1940", "Alexandria Egypt", "Alexandria 1940"], ["alexandria"]),
 "gibraltar": (["Gibraltar 1940", "Gibraltar harbour", "Gibraltar 1939"], ["gibraltar"]),
 "washington": (["White House 1940", "Washington 1940", "Washington DC 1939"], ["washington", "white house"]),
 "berlin": (["Berlin 1940", "Reichstag 1940", "Berlin 1939 street"], ["berlin", "reichstag"]),
 "rome": (["Rome 1940", "Piazza Venezia 1940", "Rome 1939"], ["roma", "rome", "venezia"]),
 "dublin": (["Dublin 1940", "Dublin street", "Dublin 1939"], ["dublin"]),
 "london_rooftops": (["London rooftops 1940", "London night Blitz searchlights", "London searchlights 1940"], ["london", "searchlight", "blitz"]),
 "countryside": (["English countryside 1940", "Kent countryside", "England countryside 1939"], ["countryside", "kent", "england", "landscape"]),
 "stanmore": (["Stanmore London", "RAF Stanmore", "Stanmore church"], ["stanmore"]),
 "london": (["London 1940 street", "London 1939 street", "London street 1940s"], ["london"]),
}

places = json.load(open(os.path.join(os.path.dirname(__file__), "..", "..", "content", "data", "places.json"), encoding="utf-8"))["places"]
ids = [p["id"] for p in places]
missing = [i for i in ids if i not in P]
items = [{"id": i, "queries": P[i][0], "require": P[i][1]} for i in ids if i in P]
out = os.path.join(os.path.dirname(__file__), "manifest_places.json")
json.dump({"items": items}, open(out, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print("items", len(items), "missing", missing, "extra", [k for k in P if k not in ids])
