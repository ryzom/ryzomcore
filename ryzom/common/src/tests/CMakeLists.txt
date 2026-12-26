# Tests of game_share that need no shard and no data: the inventory slot and the item info as they go between the
# server and the client (inventories.h, item_infos.h), and the brick ids of the slot (brick_id_packing.h).

add_test_executable(ryzom_game_share_test
        test_context.cpp
        item_slot.test.cpp
        item_infos.test.cpp
        brick_id_packing.test.cpp
)
target_link_libraries(ryzom_game_share_test
        PRIVATE
        Ryzom::gameshare
        NeL::misc
)
