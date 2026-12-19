const DB_NAME='maati-worlds-v1',STORE='worlds';

function openDB(){
  return new Promise((resolve,reject)=>{
    const req=indexedDB.open(DB_NAME,1);
    let blocked=false;
    req.onupgradeneeded=()=>{
      if(!req.result.objectStoreNames.contains(STORE))req.result.createObjectStore(STORE,{keyPath:'id'});
    };
    req.onsuccess=()=>{if(blocked){req.result.close();return;}resolve(req.result);};
    req.onerror=()=>reject(req.error||new Error('Could not open world storage'));
    req.onblocked=()=>{blocked=true;reject(new Error('World storage upgrade is blocked by another tab'));};
  });
}

async function withDB(work){
  const db=await openDB();
  try{return await work(db);}
  finally{db.close();}
}

function transact(db,mode,operation){
  return new Promise((resolve,reject)=>{
    let result;
    let tx;
    try{
      tx=db.transaction(STORE,mode);
      result=operation(tx.objectStore(STORE));
    }catch(error){reject(error);return;}
    tx.oncomplete=()=>resolve(result?.result);
    tx.onerror=()=>reject(tx.error||new Error('World storage transaction failed'));
    tx.onabort=()=>reject(tx.error||new Error('World storage transaction was aborted'));
  });
}

export async function saveWorld(data){
  try{
    if(navigator.storage?.persist)await navigator.storage.persist();
    await withDB(db=>transact(db,'readwrite',store=>store.put({...data,id:'main',savedAt:Date.now()})));
    return true;
  }catch{
    try{
      localStorage.setItem('maati-world-fallback',JSON.stringify({...data,id:'main',savedAt:Date.now()}));
      return true;
    }catch{return false;}
  }
}

export async function loadWorld(){
  try{
    const value=await withDB(db=>transact(db,'readonly',store=>store.get('main')));
    if(value&&typeof value==='object'&&value.id==='main')return value;
  }catch{}
  try{
    const value=JSON.parse(localStorage.getItem('maati-world-fallback')||'null');
    return value&&typeof value==='object'&&value.id==='main'?value:null;
  }catch{return null;}
}