import os
from unittest.mock import patch
import ai_console as ai
import credentials

with patch.dict(os.environ,{},clear=True),patch('credentials._secret') as secret, \
     patch('sys.stdin.isatty',return_value=True),patch('getpass.getpass') as prompt, \
     patch('ai_console.request',return_value=('TITLE SYSTEM\nBAR CPU',1,1)) as api:
    db={}
    def backend(action,value=None):
        if action=='store':
            db['key']=value
        if action=='clear':
            db.clear()
        return db.get('key','')
    secret.side_effect=backend
    prompt.return_value='test-first'
    assert ai.prepare().key==ai.prepare().key=='test-first'
    prompt.assert_called_once()
    prompt.return_value='test-next'
    api.side_effect=ai.Problem('OpenAI HTTP 401')
    try:
        ai.prepare(replace=True)
    except RuntimeError:
        pass
    else:
        raise AssertionError('401 accepted')
    assert db['key']=='test-first'
    api.side_effect=None
    ai.prepare(replace=True)
    assert db['key']=='test-next'
    os.environ['OPENAI_API_KEY']='test-env'
    assert ai.prepare().key=='test-env' and db['key']=='test-next'
    credentials.forget()
    assert not db

with patch('subprocess.run') as run:
    run.return_value.returncode=0
    run.return_value.stdout=''
    credentials.save('test-secret')
    assert run.call_args.kwargs['input']=='test-secret'
    assert 'test-secret' not in str(run.call_args.args)
print('Credential lifecycle PASS')
