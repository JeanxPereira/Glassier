# Shard, the tool: the recipe of a program and a release's map. The maps are in Maps/, one for each release.
add_executable(ShardTool Main.cpp Disk.cpp Program.cpp)
add_executable(Glassier::ShardTool ALIAS ShardTool)
set_target_properties(ShardTool PROPERTIES OUTPUT_NAME Shard)
target_link_libraries(ShardTool PRIVATE Shard)
glassier_target_warnings(ShardTool)
