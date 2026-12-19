export class SurvivalSystem {
  constructor(){this.reset();}
  reset(){this.foodClock=0;this.damageClock=0;this.regenClock=0;this.lastY=0;this.fallDistance=0;this.deaths=0;}
  update(dt,player,{sprinting=false}={}){
    this.foodClock+=dt*(sprinting?1.8:1);
    if(this.foodClock>=18){this.foodClock=0;player.food=Math.max(0,player.food-1);}
    if(player.food===0){this.damageClock+=dt;if(this.damageClock>=5){this.damageClock=0;player.health=Math.max(0,player.health-1);}}
    else if(player.food>=82 && player.health<100){this.regenClock+=dt;if(this.regenClock>=4){this.regenClock=0;player.health=Math.min(100,player.health+1);}}
    if(player.position.y<this.lastY)this.fallDistance+=this.lastY-player.position.y;
    if(player.grounded){if(this.fallDistance>3){player.health=Math.max(0,player.health-Math.floor(this.fallDistance-3));}this.fallDistance=0;}
    this.lastY=player.position.y;
    if(player.health<=0){
      this.deaths++;player.health=75;player.food=65;player.position.copy(player.lastSafe);player.velocity.set(0,0,0);
      player.grounded=false;player.jumpRequested=false;player.resetRenderInterpolation?.();
      this.fallDistance=0;this.lastY=player.position.y;this.damageClock=0;this.regenClock=0;
      return 'You were defeated. You wake at your last safe place.';
    }
    return null;
  }
  eat(inventory,player,key){const food={COOKED_MEAT:32,RAW_MEAT:12,WHEAT:8};const value=food[key];if(!value||player.food>=100||!inventory.take(key,1))return false;player.food=Math.min(100,player.food+value);return true;}
}