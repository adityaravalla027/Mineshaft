export const RECIPES = [
  { id:'PLANKS', name:'Oak Planks ×4', result:'PLANKS', count:4, ingredients:{WOOD:1}, station:'Hand craft' },
  { id:'STICKS', name:'Sticks ×4', result:'STICKS', count:4, ingredients:{PLANKS:2}, station:'Hand craft' },
  { id:'CRAFTING_TABLE', name:'Crafting Table', result:'CRAFTING_TABLE', count:1, ingredients:{PLANKS:4}, station:'Hand craft' },
  { id:'WOODEN_PICKAXE', name:'Wooden Pickaxe', result:'WOODEN_PICKAXE', count:1, ingredients:{PLANKS:3,STICKS:2}, station:'Crafting Table' },
  { id:'WOODEN_AXE', name:'Wooden Axe', result:'WOODEN_AXE', count:1, ingredients:{PLANKS:3,STICKS:2}, station:'Crafting Table' },
  { id:'WOODEN_SHOVEL', name:'Wooden Shovel', result:'WOODEN_SHOVEL', count:1, ingredients:{PLANKS:1,STICKS:2}, station:'Crafting Table' },
  { id:'WOODEN_HOE', name:'Wooden Hoe', result:'WOODEN_HOE', count:1, ingredients:{PLANKS:2,STICKS:2}, station:'Crafting Table' },
  { id:'WOODEN_SWORD', name:'Wooden Sword', result:'WOODEN_SWORD', count:1, ingredients:{PLANKS:2,STICKS:1}, station:'Crafting Table' },
  { id:'FURNACE', name:'Stone Furnace', result:'FURNACE', count:1, ingredients:{COBBLESTONE:8}, station:'Hand craft' },
  { id:'TORCH', name:'Torches ×4', result:'TORCH', count:4, ingredients:{COAL:1,STICKS:1}, station:'Hand craft' },
  { id:'STONE_PICKAXE', name:'Stone Pickaxe', result:'STONE_PICKAXE', count:1, ingredients:{COBBLESTONE:3,STICKS:2}, station:'Crafting Table' },
  { id:'STONE_AXE', name:'Stone Axe', result:'STONE_AXE', count:1, ingredients:{COBBLESTONE:3,STICKS:2}, station:'Crafting Table' },
  { id:'STONE_SHOVEL', name:'Stone Shovel', result:'STONE_SHOVEL', count:1, ingredients:{COBBLESTONE:1,STICKS:2}, station:'Crafting Table' },
  { id:'STONE_HOE', name:'Stone Hoe', result:'STONE_HOE', count:1, ingredients:{COBBLESTONE:2,STICKS:2}, station:'Crafting Table' },
  { id:'STONE_SWORD', name:'Stone Sword', result:'STONE_SWORD', count:1, ingredients:{COBBLESTONE:2,STICKS:1}, station:'Crafting Table' },
  { id:'IRON_INGOT', name:'Iron Ingot', result:'IRON_INGOT', count:1, ingredients:{IRON_ORE:1,COAL:1}, station:'Furnace' },
  { id:'IRON_PICKAXE', name:'Iron Pickaxe', result:'IRON_PICKAXE', count:1, ingredients:{IRON_INGOT:3,STICKS:2}, station:'Crafting Table' },
  { id:'IRON_AXE', name:'Iron Axe', result:'IRON_AXE', count:1, ingredients:{IRON_INGOT:3,STICKS:2}, station:'Crafting Table' },
  { id:'IRON_SHOVEL', name:'Iron Shovel', result:'IRON_SHOVEL', count:1, ingredients:{IRON_INGOT:1,STICKS:2}, station:'Crafting Table' },
  { id:'IRON_HOE', name:'Iron Hoe', result:'IRON_HOE', count:1, ingredients:{IRON_INGOT:2,STICKS:2}, station:'Crafting Table' },
  { id:'IRON_SWORD', name:'Iron Sword', result:'IRON_SWORD', count:1, ingredients:{IRON_INGOT:2,STICKS:1}, station:'Crafting Table' },
];
export const ITEM_META = {
  STICKS:{name:'Sticks',icon:'🥢'}, WOODEN_PICKAXE:{name:'Wooden Pickaxe',icon:'⛏️'}, WOODEN_AXE:{name:'Wooden Axe',icon:'🪓'}, WOODEN_SWORD:{name:'Wooden Sword',icon:'🗡️'},
  STONE_PICKAXE:{name:'Stone Pickaxe',icon:'⛏️'}, STONE_AXE:{name:'Stone Axe',icon:'🪓'}, STONE_SWORD:{name:'Stone Sword',icon:'🗡️'},
  WOODEN_SHOVEL:{name:'Wooden Shovel',icon:'🪏'}, STONE_SHOVEL:{name:'Stone Shovel',icon:'🪏'},
  WOODEN_HOE:{name:'Wooden Hoe',icon:'⚒️'}, STONE_HOE:{name:'Stone Hoe',icon:'⚒️'},
  IRON_PICKAXE:{name:'Iron Pickaxe',icon:'⛏️'}, IRON_AXE:{name:'Iron Axe',icon:'🪓'},
  IRON_SHOVEL:{name:'Iron Shovel',icon:'🪏'}, IRON_HOE:{name:'Iron Hoe',icon:'⚒️'}, IRON_SWORD:{name:'Iron Sword',icon:'🗡️'},
  TORCH:{name:'Torch',icon:'🔦'}, IRON_INGOT:{name:'Iron Ingot',icon:'🔩'}, WHEAT:{name:'Wheat',icon:'🌾'}, WHEAT_SEEDS:{name:'Wheat Seeds',icon:'🌱'}, RAW_MEAT:{name:'Raw Meat',icon:'🍖'}, COOKED_MEAT:{name:'Cooked Meat',icon:'🍗'},
};
export function canCraft(inventory, recipe) {
  const hasIngredients=Object.entries(recipe.ingredients).every(([key,n]) => inventory.count(key) >= n);
  return hasIngredients && (typeof inventory.canAdd !== 'function' || inventory.canAdd(recipe.result));
}
export function craft(inventory, recipeId, context={}) {
  const recipe=RECIPES.find(r=>r.id===recipeId);
  if(!recipe) return {ok:false,reason:'Unknown recipe'};
  if(typeof inventory.canAdd==='function'&&!inventory.canAdd(recipe.result)) return {ok:false,reason:'You already carry this tool. Use it until it breaks before crafting another.'};
  if(!canCraft(inventory,recipe)) return {ok:false,reason:'Missing ingredients'};
  if(recipe.station==='Crafting Table' && !context.nearCraftingTable) return {ok:false,reason:'Place a crafting table nearby'};
  if(recipe.station==='Furnace' && !context.nearFurnace) return {ok:false,reason:'Use a furnace to smelt this'};
  for(const [key,n] of Object.entries(recipe.ingredients)) inventory.take(key,n);
  inventory.add(recipe.result,recipe.count);
  return {ok:true,recipe};
}